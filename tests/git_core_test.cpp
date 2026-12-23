#include "git.h"
#include "fs_helpers.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
void write(const fs::path& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }
std::string read(const fs::path& path) { std::ifstream in(path, std::ios::binary); return {std::istreambuf_iterator<char>(in),{}}; }
std::string read_lines(const fs::path& path) {
    auto text = read(path);
    for (size_t pos = 0; (pos = text.find("\r\n",pos)) != std::string::npos; ++pos) text.erase(pos,1);
    return text;
}
const eg::File& file_named(const eg::Snapshot& s, const std::string& name) {
    auto f = std::find_if(s.files.begin(),s.files.end(),[&](const auto& f) { return f.path == name; });
    require(f != s.files.end(),"Expected changed file is missing"); return *f;
}

int main(int argc, char** argv) {
    fs::path base = eg::make_scratch_directory("easy-git-test-");
    fs::path root = base / "orbit workspace 中文";
    bool keep = argc > 1 && std::string(argv[1]) == "--keep";
    try {
#ifdef _WIN32
        // Windows ships no printf/false/sleep; the same runner contract is probed
        // through Git, which must also receive these arguments literally.
        std::string literal_text = "中文 folder $(literal) ; & | [x]";
        fs::path probe_dir = eg::make_scratch_directory("easy-git-probe-");
        eg::Git probe(probe_dir.string());
        probe.checked({"init","--initial-branch=probe"});
        probe.checked({"config","test.literal",literal_text});
        require(probe.checked({"config","--get","test.literal"}) == literal_text + "\n",
                "Process arguments were not preserved");
        eg::remove_tree(probe_dir);
        require(eg::run_process({"cmd","/c","exit","3"}).code == 3, "Dialog cancellation exit code lost");
        auto cancelled = std::make_shared<std::atomic_bool>(true);
        require(eg::run_process({"ping","-n","30","127.0.0.1"}, cancelled, 0).code == 124, "Dialog process did not cancel");
#else
        auto literal = eg::run_process({"printf", "%s", "中文 folder $(literal)\n"});
        require(literal.code == 0 && literal.out == "中文 folder $(literal)\n", "Process arguments were not preserved");
        require(eg::run_process({"false"}).code == 1, "Dialog cancellation exit code lost");
        auto cancelled = std::make_shared<std::atomic_bool>(true);
        require(eg::run_process({"sleep", "10"}, cancelled, 0).code == 124, "Dialog process did not cancel");
#endif
        fs::create_directory(root);
        eg::Git git(root.string());
        git.checked({"init","--initial-branch=main"});
        git.checked({"config","user.name","Alex Chen"});
        git.checked({"config","user.email","test@example.invalid"});
        git.checked({"config","commit.gpgsign","false"});
        auto empty = git.load();
        require(!empty.has_head && empty.head_id.empty() && empty.commits.empty() && empty.branch == "main","Empty repository failed");

        std::string special = "设计 notes ; $(touch SHOULD_NOT_EXIST) [x].txt";
        write(root / special,"first version\n");
        auto s = git.load(); auto f = file_named(s,special);
        require(f.index == '?' && git.diff(f,false).find("+first version") != std::string::npos,"Untracked diff failed");
        git.stage(f);
        write(root / special,"second version\n");
        s = git.load(); f = file_named(s,special);
        require(f.staged() && f.unstaged(),"Partial staging state lost");
        git.unstage(f,false);
        require(fs::exists(root / special) && file_named(git.load(),special).index == '?',"Unborn unstage lost content");
        git.stage(f); git.commit("Initialize repository workspace");
        require(!fs::exists(root / "SHOULD_NOT_EXIST"),"Shell injection in filename");
        require(git.load().files.empty(),"First commit did not clean index");
        require(git.commit_detail(git.load().commits[0].id).find("second version") != std::string::npos,"Root commit diff failed");
        auto first = git.load().commits.front();
        auto first_files = git.commit_files(first);
        require(first_files.size() == 1 && first_files[0].path == special && first_files[0].index == 'A',"Root commit files failed");
        require(git.commit_diff(first,first_files[0]).find("+second version") != std::string::npos,"Root per-file diff failed");

        fs::create_directory(root / "src"); write(root / "src" / "app.cpp","int main() { return 0; }\n");
        git.checked({"add","--all"}); git.commit("Set up the desktop application");
        require(eg::Git((root / "src").string()).load().root == root.string(),"Subdirectory root detection failed");
        write(root / special,"working tree change\n");
        s = git.load(); f = file_named(s,special); git.stage(f);
        require(git.diff(f,true).find("+working tree change") != std::string::npos,"Staged diff failed");
        git.unstage(file_named(git.load(),special),true);
        require(!file_named(git.load(),special).staged(),"Unstage failed");
        git.stage(file_named(git.load(),special)); git.commit("Refine workspace notes");

        // Win32 file names cannot hold a newline, so the rename fixture keeps the
        // CJK and separator coverage and uses the platform separator instead.
        std::string renamed = std::string("renamed 中文") + eg::unusual_name_separator + "notes.txt";
        git.checked({"mv","--",special,renamed});
        f = file_named(git.load(),renamed);
        require(f.index == 'R' && f.original == special,"NUL-separated rename parsing failed");
        git.unstage(f,true);
        require(fs::exists(root / renamed),"Unstage rename deleted working file");
        git.checked({"add","--all"}); git.commit("Organize design documentation");
        auto rename_commit = git.load().commits.front();
        auto renamed_files = git.commit_files(rename_commit);
        require(renamed_files.size() == 1 && renamed_files[0].path == renamed && renamed_files[0].original == special,
            "Commit rename paths with newline were lost");
        require(git.commit_diff(rename_commit,renamed_files[0]).find("rename from") != std::string::npos,"Rename diff failed");

        git.checked({"switch","-c","feature/commit-graph"});
        write(root / "graph.cpp","// draw lanes\n"); git.checked({"add","--all"}); git.commit("Draw colored commit lanes");
        write(root / "graph.cpp","// draw lanes and merge curves\n"); git.checked({"add","--all"}); git.commit("Connect merge parents with curves");
        git.checked({"switch","--","main"});
        write(root / "theme.cpp","// slate and mint\n"); git.checked({"add","--all"}); git.commit("Add the slate workspace theme");
        git.checked({"merge","--no-ff","feature/commit-graph","-m","Merge commit graph into workspace"});
        git.checked({"tag","--","v0.1.0"});
        s = git.load();
        require(s.commits.front().parents.size() == 2,"Merge parents lost");
        auto merged_files = git.commit_files(s.commits.front());
        require(merged_files.size() == 1 && merged_files[0].path == "graph.cpp","Merge file list is not relative to first parent");
        auto merged_diff = git.commit_diff(s.commits.front(),merged_files[0]);
        require(merged_diff.find("+// draw lanes and merge curves") != std::string::npos && merged_diff.find("theme.cpp") == std::string::npos,
            "Commit diff included unrelated files");
        auto graph = eg::layout_graph(s.commits);
        require(graph.size() == s.commits.size() && graph.front().width == 2,"Graph fork missing");
        for (const auto& row : graph) for (const auto& edge : row.segments)
            require(edge.from >= 0 && edge.to >= 0 && edge.from < row.width && edge.to < row.width,"Graph lane out of bounds");
        auto page = git.load(2);
        require(page.commits.size() == 2 && page.more,"History pagination failed");
        git.checked({"switch","--detach",s.commits.back().id});
        auto detached = git.load();
        require(detached.branch.rfind("Detached at ",0) == 0 && detached.head_id == s.commits.back().id,"Detached HEAD failed");
        git.checked({"switch","--","main"});

        git.checked({"switch","-c","feature/file-preview"});
        fs::remove(root / "theme.cpp"); write(root / "asset.bin",std::string("binary\0data",11));
        git.checked({"add","--all"}); git.commit("Preview deleted and binary files");
        auto preview_commit = git.load().commits.front();
        auto preview_files = git.commit_files(preview_commit);
        require(preview_files.size() == 2,"Deleted/binary commit file list failed");
        for (const auto& file : preview_files) {
            auto patch = git.commit_diff(preview_commit,file);
            if (file.path == "theme.cpp") require(file.index == 'D' && patch.find("deleted file mode") != std::string::npos,"Deleted file diff failed");
            else require(file.path == "asset.bin" && patch.find("Binary files") != std::string::npos,"Binary file diff failed");
        }
        git.checked({"switch","--","main"});

        write(root / "draft.md","draft\n");
        git.checked({"stash","push","--include-untracked","-m","Inspector layout draft"});
        require(git.load().stashes.size() == 1 && !fs::exists(root / "draft.md"),"Stash save failed");
        git.checked({"stash","apply","stash@{0}"});
        require(fs::exists(root / "draft.md") && git.load().stashes.size() == 1,"Stash apply removed saved stash");

        fs::path remote = base / "remote.git"; fs::create_directory(remote);
        eg::Git(remote.string()).checked({"init","--bare","--initial-branch=main"});
        git.checked({"remote","add","origin",remote.string()});
        git.checked({"push","-u","origin","main"}); git.checked({"fetch","--all"}); git.checked({"pull","--ff-only"});
        require(!git.run({"switch","--","missing-branch"}).error.empty(),"Git failure was hidden");

        {
            std::string original; for (int i=0;i<30;++i) original += "line " + std::to_string(i) + "\n";
            write(root/"pull-test.txt",original); git.checked({"add","pull-test.txt"}); git.commit("Pull test base"); git.checked({"push"});
            auto clone = base/"pull clone";
            git.checked({"clone","-c","core.autocrlf=true",remote.string(),clone.string()});
            eg::Git local(clone.string());
            local.checked({"config","pull.rebase","true"}); local.checked({"config","merge.autoStash","true"});
            auto upstream = original; upstream.replace(upstream.find("line 1\n"),7,"remote\n");
            write(root/"pull-test.txt",upstream); git.checked({"add","pull-test.txt"}); git.commit("Remote edit"); git.checked({"push"});
            auto edited = original; edited.replace(edited.find("line 28\n"),8,"local\n");
            write(clone/"pull-test.txt",edited); write(clone/"staged.txt","staged\n"); local.checked({"add","staged.txt"});
            local.pull();
            require(read_lines(clone/"pull-test.txt").find("remote\n")!=std::string::npos && read_lines(clone/"pull-test.txt").find("local\n")!=std::string::npos,"Pull lost non-overlapping edits");
            require(local.checked({"show",":staged.txt"})=="staged\n" && local.load().stashes.empty(),"Pull changed staged state or left a backup");
            local.checked({"add","pull-test.txt"});
            auto upstream2 = upstream; upstream2.replace(upstream2.find("line 4\n"),7,"remote two\n");
            write(root/"pull-test.txt",upstream2); git.checked({"add","pull-test.txt"}); git.commit("Second remote edit"); git.checked({"push"});
            local.pull();
            require(local.checked({"show",":pull-test.txt"}).find("local\n")!=std::string::npos &&
                    read_lines(clone/"pull-test.txt").find("remote two\n")!=std::string::npos,"Pull lost staged edits in the same file");
            upstream = upstream2;
            auto conflict = upstream; conflict.replace(conflict.find("remote\n"),7,"new remote\n");
            write(root/"pull-test.txt",conflict); git.checked({"add","pull-test.txt"}); git.commit("Conflicting edit"); git.checked({"push"});
            auto local_conflict = read_lines(clone/"pull-test.txt"); local_conflict.replace(local_conflict.find("remote\n"),7,"local conflict\n");
            write(clone/"pull-test.txt",local_conflict);
            auto head_before = local.checked({"rev-parse","HEAD"});
            auto index_before = local.checked({"ls-files","--stage"});
            auto stash_before = local.checked({"stash","list"});
            auto worktrees_before = local.checked({"worktree","list","--porcelain"});
            std::string error; try { local.pull(); } catch (const std::exception& e) { error = e.what(); }
            require(error.find("Pull stopped") != std::string::npos && read(clone/"pull-test.txt")==local_conflict &&
                    local.checked({"rev-parse","HEAD"})==head_before && local.checked({"ls-files","--stage"})==index_before &&
                    local.checked({"stash","list"})==stash_before,"Conflicting pull changed HEAD, the index, local edits or stashes");
            require(local.checked({"rev-parse","origin/main"})==git.checked({"rev-parse","HEAD"}),
                    "Pull did not fetch the incoming commit before checking conflicts");
            require(local.checked({"worktree","list","--porcelain"})==worktrees_before,"Pull conflict left a temporary worktree");
        }

        // Octopus merge, shared ancestor, and an unrelated root exercise lane continuity.
        auto node = [](const char* id, std::vector<std::string> parents) { eg::Commit c; c.id=id; c.parents=std::move(parents); return c; };
        std::vector<eg::Commit> synthetic = {node("M",{"A","B","C"}),node("A",{"R"}),
            node("B",{"R"}),node("C",{"R"}),node("R",{}),node("U",{})};
        auto rows = eg::layout_graph(synthetic);
        require(rows[0].width == 3 && rows[4].lane == 0 && rows[5].lane == 0,"Octopus graph layout failed");
        std::vector<std::string> active;
        for (size_t i=0; i<synthetic.size(); ++i) {
            const auto& row=rows[i];
            for (const auto& edge : row.segments) if (edge.incoming)
                require(size_t(edge.from)<active.size() && !active[edge.from].empty(),"Broken incoming graph lane");
            active.resize(row.width);
            active[row.lane].clear();
            size_t parent = 0;
            for (const auto& edge : row.segments) if (!edge.incoming && edge.from == row.lane)
                active[edge.to] = synthetic[i].parents.at(parent++);
            require(parent == synthetic[i].parents.size(),"Missing parent edge");
        }
        std::string conflict = "UU conflict.txt"; conflict.push_back('\0');
        require(eg::parse_status(conflict)[0].conflicted(),"Conflict detection failed");
        bool malformed = false;
        try { eg::parse_status("R  incomplete"); } catch (const std::exception&) { malformed = true; }
        require(malformed,"Malformed rename record accepted");
        bool blank = false;
        try { git.commit(" \n\t"); } catch (const std::exception&) { blank = true; }
        require(blank,"Blank commit accepted");

        write(root / "src" / "app.cpp","int main() {\n    // Restore window state\n    return 0;\n}\n");
        git.stage(file_named(git.load(),"src/app.cpp"));
        {
            auto history_root = base/"file-history"; fs::create_directory(history_root);
            eg::Git history(history_root.string()); history.checked({"init","--initial-branch=main"});
            history.checked({"config","user.name","History Tester"}); history.checked({"config","user.email","history@example.invalid"});
            history.checked({"config","commit.gpgsign","false"});
#ifdef _WIN32
            // A colon cannot appear in a Win32 file name, so the magic pathspec
            // prefix is only exercised on POSIX.
            std::string old_name=std::string("old 中文")+eg::unusual_name_separator+"file.txt", new_name="glob new [x].txt";
#else
            std::string old_name=std::string("old 中文")+eg::unusual_name_separator+"file.txt", new_name=":(glob)new [x].txt";
#endif
            write(history_root/old_name,"one\ntwo\nthree\n"); history.stage({old_name}); history.commit("Create file");
            auto first = history.read_commit("HEAD");
            history.checked({"mv","--",old_name,new_name}); history.commit("Rename file");
            write(history_root/new_name,"ONE\ntwo\nthree\n"); history.stage({new_name}); history.commit("Modify file");
            auto modified = history.read_commit("HEAD");
            history.checked({"rm","--",new_name}); history.commit("Delete file");
            auto revisions = history.file_history(new_name,"HEAD");
            require(revisions.size()==4 && revisions[0].file.index=='D' && revisions[1].commit.id==modified.id &&
                    revisions[2].file.original==old_name && revisions[3].file.path==old_name && revisions[3].commit.id==first.id,
                    "File history lost deletion, rename, root commit or literal paths");
            require(history.commit_diff(revisions[1].commit,revisions[1].file).find("+ONE")!=std::string::npos &&
                    history.commit_diff(revisions[3].commit,revisions[3].file).find("+one")!=std::string::npos,"Historical diff used the wrong path or revision");
            require(history.file_history(new_name,modified.id,2).size()==2 && history.file_history("never-committed","HEAD").empty(),"History limit, base revision or empty history failed");
            history.checked({"switch","-c","history-side",modified.id});
            write(history_root/"other.txt","side\n"); history.stage({"other.txt"}); history.commit("Other file");
            history.checked({"switch","main"}); history.checked({"merge","--no-ff","history-side","-m","Merge side"});
            auto merged = history.file_history(new_name,"HEAD");
            require(!merged.empty() && std::all_of(merged.begin(),merged.end(),[&](const auto& r) { return r.file.path==new_name || r.file.path==old_name; }),"Merge history included an unrelated file");
        }
        std::cout << "PASS: empty repo, literal paths, diff, stage/unstage, commit, rename, merge graph, pagination, detached HEAD, stash and local remote\n";
        if (keep) std::cout << root.string() << '\n';
        else eg::remove_tree(base);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << "\nFixture: " << root << '\n';
        if (!keep) eg::remove_tree(base);
        return 1;
    }
}
