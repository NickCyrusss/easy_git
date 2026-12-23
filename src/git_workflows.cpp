#include "git.h"
#include "fs_helpers.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <set>
#include <stdexcept>

namespace eg {
namespace {
namespace fs = std::filesystem;
std::string trim(std::string s) { while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back(); return s; }
std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> result;
    for (size_t i = 0; i < text.size();) {
        auto end = text.find('\n',i); if (end == std::string::npos) end = text.size()-1;
        result.push_back(text.substr(i,end-i+1)); i = end+1;
    }
    return result;
}
std::string read_file(const fs::path& path) {
    if (fs::file_size(path) > 1024*1024) throw std::runtime_error("The editor supports files up to 1 MiB.");
    std::ifstream stream(path,std::ios::binary);
    if (!stream) throw std::runtime_error("Cannot read file.");
    return {std::istreambuf_iterator<char>(stream),{}};
}
// Git diffs the worktree in index form, so with core.autocrlf the text we compare
// against has LF endings even when the file on disk uses CRLF.
std::string strip_carriage_returns(const std::string& text) {
    std::string out; out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r' && i+1 < text.size() && text[i+1] == '\n') continue;
        out.push_back(text[i]);
    }
    return out;
}
std::string restore_carriage_returns(const std::string& text) {
    std::string out; out.reserve(text.size() + text.size()/16);
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\n' && (i == 0 || text[i-1] != '\r')) out.push_back('\r');
        out.push_back(text[i]);
    }
    return out;
}
// Never follow a conflict path or its parents out of the working repository.
fs::path regular_path(const std::string& root,const std::string& name) {
    fs::path rel(name), base = fs::canonical(root);
    if (rel.empty() || rel.is_absolute()) throw std::runtime_error("Invalid file path.");
    for (const auto& part : rel) if (part == ".." || part == ".git") throw std::runtime_error("Invalid file path.");
    auto path = base / rel;
    auto parent = fs::weakly_canonical(path.parent_path()).lexically_relative(base);
    if (parent.empty() || *parent.begin() == "..") throw std::runtime_error("File path escapes the repository.");
    auto status = fs::symlink_status(path);
    if (fs::exists(status) && !fs::is_regular_file(status)) throw std::runtime_error("Use whole-file Git operations for symlinks and submodules.");
    return path;
}
struct TempFile {
    std::string path;
    // An empty directory means a writable scratch directory; callers that rename
    // the file into the worktree pass that worktree directory instead.
    explicit TempFile(const std::string& text,std::filesystem::path directory = {},
                      std::string prefix = "easy-git-content-") {
        if (directory.empty()) directory = scratch_directory();
        if (directory.empty()) throw std::runtime_error("Cannot create temporary file.");
        path = write_temporary_file(directory,std::move(prefix),text);
    }
    ~TempFile() { std::error_code ignored; fs::remove(path,ignored); }
};
struct Entry { std::string mode, oid; };
Entry index_entry(const std::string& listing) {
    Entry e; std::istringstream stream(listing); stream >> e.mode >> e.oid; return e;
}
struct Replacement { std::vector<int> removed, added; };
std::vector<Replacement> replacements(const std::vector<std::string>& patch) {
    std::vector<Replacement> result; Replacement block; bool hunk = false;
    auto flush = [&] {
        if (!block.removed.empty() && !block.added.empty()) result.push_back(std::move(block));
        block = {};
    };
    for (int i = 0; i < int(patch.size()); ++i) {
        const auto& row = patch[i];
        if (row.rfind("@@ ",0) == 0) { flush(); hunk = true; }
        else if (hunk && !row.empty() && (row[0] == '-' || row[0] == '+')) {
            if (row[0] == '-' && !block.added.empty()) flush();
            (row[0] == '-' ? block.removed : block.added).push_back(i);
        } else if (row.rfind("\\ No newline",0) != 0) {
            flush();
            if (row.empty() || row[0] != ' ') hunk = false;
        }
    }
    flush(); return result;
}
std::string selected_content(const std::string& baseline,const std::string& preview,const std::vector<int>& selected,bool reverse) {
    auto original = lines(baseline), patch = lines(preview);
    auto expanded = expand_line_selection(preview,selected);
    std::set<int> selection(expanded.begin(),expanded.end());
    if (selection.empty()) throw std::runtime_error("Select added or removed lines.");
    std::string result; size_t cursor = 0; bool hunk = false; int used = 0;
    auto append = [&](const std::string& line) {
        if (!result.empty() && result.back() != '\n' && !line.empty())
            throw std::runtime_error("This selection joins lines without a final newline. Select the complete replacement hunk.");
        result += line;
    };
    std::vector<int> order;
    for (int i = 0; i < int(patch.size()); ++i) order.push_back(i);
    // Apply paired replacements in file order, retaining unselected neighbors in place.
    for (const auto& block : replacements(patch)) if (block.removed.size() == block.added.size()) {
        auto positions = block.removed;
        positions.insert(positions.end(),block.added.begin(),block.added.end());
        for (size_t i = 0; i < block.removed.size(); ++i) {
            order[positions[2*i]] = block.removed[i];
            order[positions[2*i+1]] = block.added[i];
        }
    }
    for (int i : order) {
        auto row = patch[i];
        if (row.rfind("@@ ",0) == 0) {
            int start = 0, count = 1; auto offset = reverse ? row.find(" +") : row.find(" -");
            if (offset == std::string::npos || sscanf(row.c_str()+offset+2,"%d,%d",&start,&count) < 1)
                throw std::runtime_error("Invalid diff hunk.");
            size_t position = size_t(count == 0 ? start : start-1);
            if (position < cursor || position > original.size()) throw std::runtime_error("Diff does not match the file.");
            while (cursor < position) append(original[cursor++]);
            hunk = true; continue;
        }
        if (!hunk || row.empty() || row[0] == '\\') continue;
        char sign = row[0]; if (sign != ' ' && sign != '+' && sign != '-') { hunk = false; continue; }
        std::string content = row.substr(1);
        if (i+1 < int(patch.size()) && patch[i+1].rfind("\\ No newline",0) == 0 && !content.empty() && content.back() == '\n') content.pop_back();
        bool chosen = selection.count(i) && sign != ' ';
        if (chosen) ++used;
        char action = reverse ? (sign == '+' ? '-' : sign == '-' ? '+' : ' ') : sign;
        if (action == '+') { if (chosen) append(content); }
        else {
            if (cursor >= original.size() || original[cursor] != content) throw std::runtime_error("Diff content no longer matches the file.");
            if (action == ' ' || !chosen) append(original[cursor]);
            ++cursor;
        }
    }
    if (used != int(selection.size())) throw std::runtime_error("Select only changed text lines inside a diff hunk.");
    while (cursor < original.size()) append(original[cursor++]);
    return result;
}
std::pair<std::string,std::string> remote_branch(const Git& git,const Ref& ref) {
    auto name = ref.full.substr(std::string("refs/remotes/").size());
    std::istringstream names(git.checked({"remote"})); std::string best;
    for (std::string remote; std::getline(names,remote);)
        if (name.rfind(remote+"/",0) == 0 && remote.size() > best.size()) best = remote;
    if (best.empty() || name.substr(best.size()+1) == "HEAD") throw std::runtime_error("Select a remote branch, not a symbolic remote HEAD.");
    return {best,"refs/heads/"+name.substr(best.size()+1)};
}
}
std::vector<int> expand_line_selection(const std::string& preview,const std::vector<int>& selected) {
    std::set<int> selection(selected.begin(),selected.end());
    for (const auto& block : replacements(lines(preview))) {
        const auto& removed = block.removed;
        const auto& added = block.added;
        if (removed.size() == added.size()) {
            for (size_t i = 0; i < removed.size(); ++i)
                if (selection.count(removed[i]) || selection.count(added[i])) {
                    selection.insert(removed[i]); selection.insert(added[i]);
                }
        } else if (std::any_of(removed.begin(),removed.end(),[&](int i) { return selection.count(i); }) ||
                   std::any_of(added.begin(),added.end(),[&](int i) { return selection.count(i); })) {
            selection.insert(removed.begin(),removed.end()); selection.insert(added.begin(),added.end());
        }
    }
    return {selection.begin(),selection.end()};
}
void Git::stage_lines(const File& file,bool unstage,const std::string& preview,const std::vector<int>& selected) const {
    if (file.conflicted() || !file.original.empty()) throw std::runtime_error("Resolve conflicts or stage renames as a whole file first.");
    auto path = regular_path(root_,file.path);
    auto signature = checked({"ls-files","--stage","-z","--",file.path});
    if (diff(file,unstage) != preview) throw std::runtime_error("The diff changed. Refresh and select lines again.");
    auto entry = index_entry(signature);
    if (!entry.mode.empty() && entry.mode != "100644" && entry.mode != "100755") throw std::runtime_error("Partial staging requires a regular text file.");
    auto baseline = entry.oid.empty() ? std::string() : checked({"cat-file","blob",entry.oid});
    if (baseline.find('\0') != std::string::npos || preview.find("GIT binary patch") != std::string::npos)
        throw std::runtime_error("Stage binary files as a whole file.");
    auto result = selected_content(baseline,preview,selected,unstage);
    if (entry.mode.empty()) {
        if (unstage) {
            auto tree = checked({"ls-tree","-z","HEAD","--",file.path});
            entry.mode = index_entry(tree).mode;
        } else entry.mode = (fs::status(path).permissions() & fs::perms::owner_exec) != fs::perms::none ? "100755" : "100644";
    }
    bool remove = result.empty() && (unstage ? file.index == 'A' : file.worktree == 'D');
    TempFile content(result);
    auto oid = trim(checked({"hash-object","-w","--no-filters",content.path}));
    if (checked({"ls-files","--stage","-z","--",file.path}) != signature || diff(file,unstage) != preview)
        throw std::runtime_error("File or index changed. Refresh and select lines again.");
    if (remove) checked({"update-index","--force-remove","--",file.path});
    else checked({"update-index","--add","--cacheinfo",entry.mode,oid,file.path});
}
void Git::apply_file_diff(const File& file,const std::string& patch) const {
    require_idle();
    if (patch.empty() || patch.find("GIT binary patch") != std::string::npos || patch.find('\0') != std::string::npos)
        throw std::runtime_error("Only a non-binary file diff can be applied.");
    regular_path(root_,file.path);
    TempFile source(patch);
    auto include = "--include=" + file.path;
    checked({"apply","--check",include,"--",source.path});
    checked({"apply",include,"--",source.path});
}
void Git::discard_lines(const File& file,const std::string& preview,const std::vector<int>& selected) const {
    if (!file.unstaged() || file.conflicted() || !file.original.empty())
        throw std::runtime_error("Discard lines requires an unstaged regular file without conflicts or renames.");
    auto path = regular_path(root_,file.path);
    auto signature = checked({"ls-files","--stage","-z","--",file.path});
    auto entry = index_entry(signature);
    if (!entry.mode.empty() && entry.mode != "100644" && entry.mode != "100755")
        throw std::runtime_error("Discard lines requires a regular text file.");
    const bool exists = fs::exists(path);
    auto original = exists ? read_file(path) : std::string();
    if (original.find('\0') != std::string::npos || preview.find("GIT binary patch") != std::string::npos)
        throw std::runtime_error("Discard binary files as a whole file.");
    if (diff(file,false) != preview) throw std::runtime_error("The diff changed. Review the file before discarding lines.");
    const bool crlf = original.find("\r\n") != std::string::npos;
    auto result = selected_content(crlf ? strip_carriage_returns(original) : original,preview,selected,true);
    // The replacement lands in the worktree, so keep the file's own line endings.
    if (crlf && !result.empty()) result = restore_carriage_returns(result);
    if (result.size() > 1024*1024) throw std::runtime_error("Partial discard supports files up to 1 MiB.");
    const bool remove = result.empty() && file.index == '?';
    auto unchanged = [&] {
        regular_path(root_,file.path);
        if (fs::exists(path) != exists || (exists && read_file(path) != original) ||
            checked({"ls-files","--stage","-z","--",file.path}) != signature || diff(file,false) != preview)
            throw std::runtime_error("File or index changed. Review the selection before discarding it.");
    };
    if (remove) { unchanged(); fs::remove(path); }
    else {
        fs::create_directories(path.parent_path());
        TempFile temp(result,path.parent_path(),".easy-git-discard-");
        auto permissions = exists ? fs::status(path).permissions() : fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read | fs::perms::others_read;
        if (!exists && entry.mode == "100755") permissions |= fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec;
        fs::permissions(temp.path,permissions);
        unchanged();
        if (!replace_file(temp.path,path)) throw std::runtime_error("Cannot replace the discarded file.");
    }
}
Conflict Git::read_conflict(const File& file) const {
    Conflict c; c.path = file.path;
    auto path = regular_path(root_,file.path);
    c.stages = checked({"ls-files","--unmerged","-z","--",file.path});
    if (c.stages.empty()) throw std::runtime_error("This file no longer has a conflict. Refresh the repository.");
    std::istringstream records(c.stages);
    for (std::string record; std::getline(records,record,'\0');) {
        std::istringstream fields(record); std::string mode,oid; int stage = 0; fields >> mode >> oid >> stage;
        if (mode != "100644" && mode != "100755") throw std::runtime_error("Resolve symlink and submodule conflicts outside the text editor.");
        auto content = checked({"cat-file","blob",oid});
        if (content.size() > 1024*1024) throw std::runtime_error("The conflict editor supports files up to 1 MiB.");
        if (stage == 1) c.base = content;
        if (stage == 2) { c.ours = content; c.has_ours = true; }
        if (stage == 3) { c.theirs = content; c.has_theirs = true; }
    }
    c.exists = fs::exists(path); if (c.exists) c.working = read_file(path);
    c.binary = c.ours.find('\0') != std::string::npos || c.theirs.find('\0') != std::string::npos || c.working.find('\0') != std::string::npos;
    return c;
}
bool has_conflict_markers(const std::string& text) {
    for (const auto& line : lines(text))
        if (line.rfind("<<<<<<<",0)==0 || line.rfind("|||||||",0)==0 || line.rfind("=======",0)==0 || line.rfind(">>>>>>>",0)==0) return true;
    return false;
}
void Git::save_resolution(const Conflict& c,const std::string& result,bool remove) const {
    auto current = read_conflict(File{c.path,{}});
    if (current.stages != c.stages || current.working != c.working || current.exists != c.exists)
        throw std::runtime_error("Conflict or working file changed. Reopen the editor before saving.");
    if (result.size() > 1024*1024) throw std::runtime_error("Resolution exceeds 1 MiB.");
    if (!remove && !c.binary && has_conflict_markers(result))
        throw std::runtime_error("Resolve all conflict markers before marking the file resolved.");
    auto path = regular_path(root_,c.path);
    if (remove) { if (c.exists) fs::remove(path); }
    else {
        fs::create_directories(path.parent_path());
        TempFile temp(result,path.parent_path(),".easy-git-resolution-");
        auto perms = c.exists ? fs::status(path).permissions() : fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read | fs::perms::others_read;
        fs::permissions(temp.path,perms);
        if (!replace_file(temp.path,path)) throw std::runtime_error("Cannot replace the resolved file.");
    }
    checked({"add","-A","--",c.path});
}
void Git::clone(const std::string& url,const std::string& destination,std::shared_ptr<std::atomic_bool> cancel) {
    if (url.empty() || destination.empty()) throw std::runtime_error("Enter a clone URL and destination.");
    auto path = fs::absolute(destination);
    if (fs::exists(path) && (!fs::is_directory(path) || !fs::is_empty(path))) throw std::runtime_error("Clone destination must be new or empty.");
    fs::create_directories(path.parent_path());
    auto source = fs::exists(url) ? fs::absolute(url).string() : url;
    Git(path.parent_path().string(),cancel).checked({"clone","--",source,path.string()});
}
void Git::initialize(const std::string& destination,const std::string& branch) {
    if (destination.empty() || branch.empty()) throw std::runtime_error("Enter a destination and initial branch.");
    auto path = fs::absolute(destination); fs::create_directories(path);
    Git git(path.string());
    if (!git.run({"rev-parse","--git-dir"}).code) throw std::runtime_error("This folder is already inside a Git repository.");
    git.checked({"check-ref-format","--branch",branch});
    git.checked({"init","--initial-branch="+branch,"--",path.string()});
}
void Git::delete_branch(const Ref& ref,bool force) const {
    require_idle();
    if (trim(checked({"rev-parse","--verify",ref.full})) != ref.id) throw std::runtime_error("Branch changed. Refresh before deleting.");
    if (ref.full.rfind("refs/heads/",0) == 0) checked({"branch",force ? "-D" : "-d","--",ref.full.substr(11)});
    else if (ref.full.rfind("refs/remotes/",0) == 0) {
        auto [remote,branch] = remote_branch(*this,ref);
        checked({"push","--force-with-lease="+branch+":"+ref.id,"--",remote,":"+branch});
    } else throw std::runtime_error("Select a local or remote branch.");
}
void Git::delete_tag(const Ref& ref) const {
    require_idle();
    if (ref.full.rfind("refs/tags/",0) != 0 || ref.object_id.empty()) throw std::runtime_error("Select a local tag.");
    // An annotated tag's own object ID lets Git reject a tag changed since selection.
    checked({"update-ref","--no-deref","-d",ref.full,ref.object_id});
}
void Git::push() const {
    auto head = run({"symbolic-ref","--quiet","HEAD"});
    if (head.code) throw std::runtime_error("Switch to a local branch before pushing.");
    auto branch = trim(head.out);
    checked({"rev-parse","--verify","HEAD"});
    auto upstream = trim(checked({"for-each-ref","--format=%(upstream)",branch}));
    if (upstream.empty()) checked({"push","--set-upstream","--","origin",branch+":"+branch});
    else checked({"push"});
}
PushTarget Git::push_target() const {
    PushTarget target; target.branch = trim(checked({"symbolic-ref","--quiet","--short","HEAD"}));
    target.local = trim(checked({"rev-parse","--verify","HEAD"}));
    auto format = checked({"for-each-ref","--format=%(upstream:remotename)%0a%(upstream:remoteref)%0a%(upstream)","refs/heads/"+target.branch});
    std::istringstream fields(format); std::string tracking;
    std::getline(fields,target.remote); std::getline(fields,target.ref); std::getline(fields,tracking);
    if (target.remote.empty() || target.remote == "." || target.ref.rfind("refs/heads/",0) != 0 || tracking.empty())
        throw std::runtime_error("Force push requires a remote tracking branch. Set an upstream and fetch first.");
    target.expected = trim(checked({"rev-parse","--verify",tracking})); return target;
}
void Git::force_push(const PushTarget& target) const {
    if (trim(checked({"rev-parse","--verify","HEAD"})) != target.local ||
        trim(checked({"symbolic-ref","--quiet","--short","HEAD"})) != target.branch)
        throw std::runtime_error("The local branch changed. Review the force push again.");
    checked({"push","--force-with-lease="+target.ref+":"+target.expected,"--",target.remote,target.local+":"+target.ref});
}
}
