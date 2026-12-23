// Exercise the real tab controller and ImGui state without a display server or a test framework.
#define EASY_GIT_UI_TEST
#include "../src/fs_helpers.h"
#include "../src/main.cpp"
#include "imgui_internal.h"
#include <iostream>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void render() {
    ImGui::Render();
    for (auto* texture : *ImGui::GetDrawData()->Textures) {
        if (texture->Status == ImTextureStatus_WantCreate) texture->SetTexID(1);
        if (texture->Status == ImTextureStatus_WantCreate || texture->Status == ImTextureStatus_WantUpdates)
            texture->SetStatus(ImTextureStatus_OK);
        else if (texture->Status == ImTextureStatus_WantDestroy) {
            texture->SetTexID(ImTextureID_Invalid); texture->SetStatus(ImTextureStatus_Destroyed);
        }
    }
}
void frame(App& app) {
    app.apply_pending_fonts();
    ImGui::NewFrame(); app.frame(false); render();
}
void settle(App& app) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    int idle_frames = 0;
    while (idle_frames < 3) {
        frame(app); std::this_thread::sleep_for(std::chrono::milliseconds(5));
        require(std::chrono::steady_clock::now() < deadline,"Background work did not finish");
        idle_frames = app.busy() ? 0 : idle_frames+1;
    }
    for (const auto& tab : app.tabs) require(tab->error.empty(),tab->error.c_str());
}

int main() {
#ifdef _WIN32
    fs::path base = eg::make_scratch_directory("easy-git-tabs-test-");
#else
    char pattern[] = "/tmp/easy-git-tabs-test-XXXXXX";
    char* dir = mkdtemp(pattern); if (!dir) return 1;
    fs::path base(dir);
#endif
    fs::path root_a = base / "仓库 A", root_b = base / "仓库 B";
    ImGui::CreateContext();
    auto& io = ImGui::GetIO(); io.DisplaySize = {1440,900}; io.DeltaTime = 1.0f/60;
    io.IniFilename = nullptr; io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    body_font = mono_font = io.Fonts->AddFontDefault();
    theme(); App app;
    try {
#ifdef _WIN32
        // The Windows CRT ships no IANA timezone database, so the zone matrix is
        // exercised on POSIX and only the fallback is checked here.
        require(local_commit_time("invalid")=="invalid","Invalid date fallback failed");
#else
        const char* tz = getenv("TZ"); bool had_tz = tz != nullptr; std::string old_tz = tz ? tz : "";
        setenv("TZ","Asia/Shanghai",1); tzset();
        require(local_commit_time("2026-01-01T23:30:00-05:00").rfind("2026-01-02 12:30:00",0)==0,"Commit offset was not converted to local timezone");
        setenv("TZ","America/New_York",1); tzset();
        require(local_commit_time("2026-07-01T12:00:00+00:00").rfind("2026-07-01 08:00:00",0)==0 &&
                local_commit_time("2026-01-01T12:00:00+00:00").rfind("2026-01-01 07:00:00",0)==0,"Commit timezone conversion ignored DST");
        setenv("TZ","UTC",1); tzset();
        require(local_commit_time("2026-01-01T00:15:00+05:30").rfind("2025-12-31 18:45:00",0)==0 && local_commit_time("invalid")=="invalid","Fractional timezone or invalid date fallback failed");
        if (had_tz) setenv("TZ",old_tz.c_str(),1); else unsetenv("TZ"); tzset();
#endif
        {
            RepoTab tab;
            for (const auto& id : {"new","middle","old"}) { eg::Commit c; c.id=id; tab.repo.commits.push_back(c); }
            tab.repo.stashes = {{"stash@{0}","old-newer","","","","old"},
                               {"stash@{1}","new-stash","","","","new"},
                               {"stash@{2}","old-older","","","","old"},
                               {"stash@{3}","unloaded-stash","","","","unloaded"}};
            tab.rebuild_history();
            std::vector<std::string> order;
            for (const auto& c : tab.history_entries) order.push_back(c.id);
            require(order==std::vector<std::string>{"new-stash","new","middle","old-newer","old-older","old"},"Stashes were not grouped next to their own base in stash order");
            eg::Commit older; older.id="unloaded"; tab.repo.commits.push_back(older); tab.rebuild_history();
            require(tab.history_entries[6].id=="unloaded-stash" && tab.history_entries[7].id=="unloaded", "Loading base history did not reveal its stash");
        }
        for (const auto& root : {root_a,root_b}) {
            fs::create_directories(root / "src");
            eg::Git git(root.string()); git.checked({"init","--initial-branch=main"});
            git.checked({"config","user.name","Tab Test"}); git.checked({"config","user.email","tabs@example.invalid"});
            git.checked({"config","commit.gpgsign","false"});
            std::ofstream(root / "src/shared.txt") << "first " << root.filename().string() << '\n';
            git.checked({"add","."}); git.commit("First commit");
            std::ofstream(root / "src/shared.txt") << "changed " << root.filename().string() << '\n';
            std::ofstream(root / "notes.txt") << "staged notes\n"; git.checked({"add","notes.txt"});
            app.open_repository(root.string());
        }
        settle(app);
        app.config_path = (base / ".easy_git").string();
        require(app.tabs.size() == 2,"Opening the second repository replaced the first");
        auto* a = app.tabs[0].get(); auto* b = app.tabs[1].get(); int a_id = a->id, b_id = b->id;
        {
            auto drag_first_tab_right = [&] {
                ImGuiWindow* window = nullptr;
                for (auto* candidate : GImGui->Windows)
                    if (candidate->Active && std::string(candidate->Name).find("/repository_tabs_") != std::string::npos) window = candidate;
                require(window != nullptr,"Repository tab bar missing");
                auto* bar = GImGui->TabBars.GetByKey(window->GetID("repositories"));
                require(bar && bar->Tabs.Size >= 2,"Repository tabs missing");
                auto id = ImHashStr(("###repo_"+std::to_string(app.tabs[0]->id)).c_str(),0,bar->ID);
                auto* item = ImGui::TabBarFindTabByID(bar,id);
                require(item != nullptr,"First repository tab missing");
                float width = item->Width;
                float x = bar->BarRect.Min.x + item->Offset + width/2;
                float y = bar->BarRect.Min.y + bar->BarRect.GetHeight()/2;
                io.AddMousePosEvent(x,y); frame(app);
                io.AddMouseButtonEvent(0,true); frame(app);
                io.AddMousePosEvent(x+width+80,y); frame(app); frame(app);
                io.AddMouseButtonEvent(0,false); frame(app); frame(app);
            };
            drag_first_tab_right();
            require(app.tabs[0]->id == b_id && app.tabs[1]->id == a_id,"Dragging did not reorder repository tabs");
            auto saved = eg::read_settings(app.config_path);
            require(saved.repositories == std::vector<std::string>{b->repo.root,a->repo.root},"Reordered tabs were not saved immediately");
            App restarted; restarted.initialize(app.config_path);
            require(restarted.tabs.size() == 2 && restarted.tabs[0]->opened_path == b->repo.root &&
                restarted.tabs[1]->opened_path == a->repo.root,"Restart did not restore repository tab order");
            restarted.shutdown();
            drag_first_tab_right();
            require(app.tabs[0]->id == a_id && app.tabs[1]->id == b_id,"Reordering tabs back failed");
        }
        eg::Git(root_a.string()).checked({"branch","external-refresh-test"});
        std::ofstream(root_a/"external-refresh.txt") << "external change\n";
        io.AddMousePosEvent(30,18); frame(app);
        io.AddMouseButtonEvent(0,true); frame(app);
        io.AddMouseButtonEvent(0,false); frame(app); frame(app);
        require(app.active == a_id,"Clicking the first repository tab did not activate it");
        settle(app);
        require(std::any_of(a->repo.refs.begin(),a->repo.refs.end(),[](const auto& ref) { return ref.name=="external-refresh-test"; }) &&
                std::any_of(a->repo.files.begin(),a->repo.files.end(),[](const auto& f) { return f.path=="external-refresh.txt"; }),"Switching repository did not refresh external branches and files");
        fs::remove(root_a/"external-refresh.txt"); eg::Git(root_a.string()).checked({"branch","-d","external-refresh-test"});
        a->load(root_a.string()); settle(app);
        auto real_refs = a->repo.refs;
        for (int i=0;i<100;++i) a->repo.refs.push_back({"refs/heads/extra"+std::to_string(i),"extra"+std::to_string(i),"unused"});
        io.DisplaySize = {1080,720}; frame(app); frame(app);
        auto local_items = [&]() -> ImGuiWindow* {
            for (auto* window : GImGui->Windows)
                if (window->Active && std::string(window->Name).find("/sidebar_")!=std::string::npos &&
                    std::string(window->Name).find("/items_")!=std::string::npos &&
                    window->ScrollMax.y > 1000) return window;
            throw std::runtime_error("Scrollable Local section missing");
        };
        auto* local = local_items(); auto* sidebar = local->ParentWindow;
        int visible_sections = 0;
        for (auto* window : GImGui->Windows) if (window->Active && window->ParentWindow==sidebar) {
            ++visible_sections;
            require(window->Pos.y >= sidebar->ClipRect.Min.y && window->Pos.y+window->Size.y <= sidebar->ClipRect.Max.y+1,"Sidebar section escaped visible bounds");
        }
        require(visible_sections==4,"Long Local list hid another sidebar section");
        float title_y = local->Pos.y-ImGui::GetFrameHeight()*0.5f-2;
        float divider_y = local->Pos.y+local->Size.y+3;
        auto old_weights = a->sidebar_weights;
        io.AddMousePosEvent(local->Pos.x+60,divider_y); frame(app);
        io.AddMouseButtonEvent(0,true); frame(app);
        io.AddMousePosEvent(local->Pos.x+60,divider_y+25); frame(app); frame(app);
        io.AddMouseButtonEvent(0,false); frame(app); frame(app);
        require(a->sidebar_weights!=old_weights && b->sidebar_weights==std::array<float,4>{1,1,1,1},"Sidebar divider did not resize or changed another tab");
        local=local_items();
        io.AddMousePosEvent(local->Pos.x+60,local->Pos.y+20); frame(app); io.AddMouseWheelEvent(0,-8); frame(app); frame(app);
        require(local->Scroll.y>0 && sidebar->Scroll.y==0,"Scrolling Local moved the section headers");
        io.AddMousePosEvent(local->Pos.x+30,title_y); frame(app);
        io.AddMouseButtonEvent(0,true); frame(app); io.AddMouseButtonEvent(0,false); frame(app); frame(app);
        require(!a->sidebar_open[0] && a->sidebar_open[3],"Local header did not collapse independently");
        io.AddMouseButtonEvent(0,true); frame(app); io.AddMouseButtonEvent(0,false); frame(app); frame(app);
        require(a->sidebar_open[0],"Collapsed Local header was not available to reopen");
        {
            auto saved_stashes = a->repo.stashes;
            a->repo.refs.clear(); a->repo.stashes.clear();
            for (int i=0;i<20;++i) {
                auto name = i==0 ? std::string("Needle/测试") : "other"+std::to_string(i);
                for (const char* prefix : {"refs/heads/","refs/remotes/","refs/tags/"})
                    a->repo.refs.push_back({std::string(prefix)+name,name,"unused"});
                a->repo.stashes.push_back({"stash@{"+std::to_string(i)+"}","id"+std::to_string(i),name,"","",""});
            }
            frame(app); frame(app);
            auto sizes = [&] {
                std::vector<float> result;
                for (auto* window : GImGui->Windows)
                    if (window->Active && window->ParentWindow==sidebar) result.push_back(window->ContentSize.y);
                return result;
            };
            auto unfiltered = sizes();
            snprintf(a->sidebar_search,sizeof(a->sidebar_search),"needle/测试"); frame(app); frame(app);
            auto filtered = sizes();
            require(unfiltered.size()==4 && filtered.size()==4,"Sidebar filtering hid section headers");
            for (size_t i=0;i<4;++i) require(filtered[i]<unfiltered[i],"Sidebar filter did not affect every section");
            require(a->sidebar_matches("NEEDLE/测试") && !a->sidebar_matches("other") && !b->sidebar_search[0],"Sidebar matching or per-tab isolation failed");
            snprintf(a->sidebar_search,sizeof(a->sidebar_search),"WORKING");
            require(a->sidebar_matches("Working changes") && !a->sidebar_matches("Needle/测试"),"Workspace filter did not match");
            a->sidebar_search[0]=0; frame(app); frame(app);
            require(sizes()==unfiltered,"Clearing sidebar filter did not restore entries");
            a->repo.stashes=std::move(saved_stashes);
        }
        a->repo.refs=std::move(real_refs); io.DisplaySize={1440,900}; frame(app);
        {
            auto click = [&](ImVec2 pos, int button = 0) {
                io.AddMousePosEvent(pos.x,pos.y); frame(app);
                io.AddMouseButtonEvent(button,true); frame(app);
                io.AddMouseButtonEvent(button,false); frame(app);
            };
            auto local_row = [&]() {
                // LOCAL is the first visible child of the sidebar.
                ImGuiWindow* first = nullptr;
                for (auto* window : GImGui->Windows)
                    if (window->Active && window->ParentWindow==sidebar && (!first || window->Pos.y<first->Pos.y)) first=window;
                require(first!=nullptr,"Local sidebar list missing");
                return ImVec2(first->Pos.x+40,first->Pos.y+13);
            };
            eg::Git git(root_a.string()); git.checked({"branch","aaa-keyboard-test"});
            a->load(root_a.string()); settle(app);
            click(local_row()); settle(app);
            io.AddInputCharactersUTF8("AAA-keyboard"); frame(app); frame(app);
            require(std::string(a->sidebar_search)=="AAA-keyboard" && !b->sidebar_search[0],"Typing after selecting a sidebar row did not search only that tab");
            io.AddKeyEvent(ImGuiMod_Ctrl,true); io.AddKeyEvent(ImGuiKey_A,true); frame(app);
            io.AddKeyEvent(ImGuiKey_A,false); io.AddKeyEvent(ImGuiMod_Ctrl,false);
            io.AddKeyEvent(ImGuiKey_Backspace,true); frame(app); io.AddKeyEvent(ImGuiKey_Backspace,false); frame(app);
            io.AddKeyEvent(ImGuiKey_Escape,true); frame(app); io.AddKeyEvent(ImGuiKey_Escape,false); frame(app);
            for (int i=0;i<30;++i) frame(app);
            auto row=local_row(); click(row); click(row); settle(app);
            require(a->repo.branch=="aaa-keyboard-test","Double-click did not switch branch after preview");
            a->command("Switch branch",{"switch","--","main"}); settle(app);
            git.checked({"branch","-d","aaa-keyboard-test"});
            auto open_combo = [&]() {
                for (int i=0;i<30;++i) frame(app);
                ImGuiWindow* toolbar=nullptr;
                for (auto* window : GImGui->Windows)
                    if (window->Active && std::string(window->Name).find("/toolbar_")!=std::string::npos) toolbar=window;
                require(toolbar!=nullptr,"Toolbar missing");
                click({toolbar->Pos.x+285+200+ImGui::GetStyle().ItemSpacing.x+30,toolbar->Pos.y+20});
                settle(app);
                require(a->branch_combo_open,"Branch dropdown did not open");
            };
            auto generation = a->operation_generation;
            open_combo();
            require(a->operation_generation==generation,"Opening dropdown started a repository refresh");
            io.AddInputCharactersUTF8("MAIN"); frame(app); frame(app);
            require(std::string(a->branch_search)=="MAIN" && RepoTab::text_matches("main",a->branch_search),"Dropdown did not focus branch search");
            click({100,880}); frame(app);
            open_combo();
            require(!a->branch_search[0] && a->operation_generation==generation,"Reopening dropdown failed to clear search or started a refresh");
            io.AddInputCharactersUTF8("main"); frame(app); frame(app);
            require(std::string(a->branch_search)=="main","Reopening dropdown did not focus search");
            click({100,880}); frame(app);
            a->load(root_a.string()); settle(app);

            const std::string tag = "refs/tags/sidebar-test";
            git.checked({"-c","tag.gpgSign=false","tag","sidebar-test"});
            a->load(root_a.string()); settle(app);
            const auto tags_id = ImHashStr("items",0,sidebar->GetID("TAGS"));
            ImGuiWindow* tags = nullptr;
            for (auto* window : GImGui->Windows)
                if (window->Active && window->ParentWindow==sidebar && window->ChildId==tags_id) tags = window;
            require(tags,"Tags sidebar list missing");
            auto delete_tag = [&](bool confirm) {
                click({tags->Pos.x+40,tags->Pos.y+13},1); frame(app); frame(app);
                require(!GImGui->OpenPopupStack.empty() && GImGui->OpenPopupStack.back().Window,"Tag context menu did not open");
                auto* menu = GImGui->OpenPopupStack.back().Window;
                const auto& style = ImGui::GetStyle();
                click({menu->Pos.x+menu->WindowPadding.x+20,menu->Pos.y+menu->WindowPadding.y+1.5f*menu->FontRefSize+8});
                frame(app); frame(app);
                auto* modal = ImGui::FindWindowByName("Confirm Git operation");
                require(a->pending_kind=="delete tag" && a->pending_ref.full==tag && modal && modal->Active,
                        "Delete tag menu item did not open confirmation for the tag");
                float confirm_width = ImGui::CalcTextSize("Confirm").x + 2*style.FramePadding.x;
                float x = modal->WindowPadding.x + (confirm ? confirm_width/2 :
                    confirm_width + style.ItemSpacing.x + ImGui::CalcTextSize("Cancel").x/2 + style.FramePadding.x);
                click({modal->Pos.x+x,modal->Pos.y+modal->Size.y-modal->WindowPadding.y-ImGui::GetFrameHeight()/2});
                settle(app);
                require(a->pending_kind.empty(),"Tag confirmation did not close");
            };
            delete_tag(false);
            require(git.run({"show-ref","--verify",tag}).code==0,"Cancel deleted the tag");
            delete_tag(true);
            require(git.run({"show-ref","--verify",tag}).code!=0 &&
                    std::none_of(a->repo.refs.begin(),a->repo.refs.end(),[&](const auto& ref) { return ref.full==tag; }) &&
                    a->history_entries.front().refs.find("sidebar-test")==std::string::npos,
                    "Confirmed tag deletion did not refresh the sidebar and graph");
        }
        snprintf(a->message,sizeof(a->message),"Draft for A"); snprintf(a->description,sizeof(a->description),"Description A");
        snprintf(b->message,sizeof(b->message),"Draft for B");
        auto change = *std::find_if(a->repo.files.begin(),a->repo.files.end(),[](const auto& f) { return f.path == "src/shared.txt"; });
        a->select_file(change,false); app.active = app.focus = b_id; settle(app);
        require(a->detail.find("changed 仓库 A") != std::string::npos && b->detail.empty(),"A's async diff leaked into B");
        require(a->selected_file == "src/shared.txt" && a->show_diff,"Selected file was lost while switching tabs");
        bool numbered = false;
        for (const auto& line : a->detail_lines) if (line.text.rfind("+changed",0) == 0) numbered = line.after == 1 && line.before == 0;
        require(numbered,"Inline diff line numbers are incorrect");

        b->select_commit(b->repo.commits.front()); settle(app);
        require(b->changed_files.size() == 1 && b->changed_files[0].path == "src/shared.txt","Commit files missing");
        b->select_file(b->changed_files[0],false); settle(app);
        require(b->detail.find("first 仓库 B") != std::string::npos && b->detail.find("仓库 A") == std::string::npos,"Commit preview crossed repositories");
        b->tree_view = true; frame(app);
        require(b->file_trees[2].directories.count("src") == 1,"Commit file tree omitted parent folder");

        a->change_file(change,false); app.active = app.focus = b_id; settle(app);
        auto staged_a = eg::Git(root_a.string()).checked({"diff","--cached","--name-only"});
        auto staged_b = eg::Git(root_b.string()).checked({"diff","--cached","--name-only"});
        require(staged_a.find("src/shared.txt") != std::string::npos && staged_b.find("src/shared.txt") == std::string::npos,
            "Background staging changed the wrong repository");
        require(a->show_diff && a->selected_staged && a->selected_file == "src/shared.txt","Staging lost the file preview");
        require(std::string(a->message) == "Draft for A" && std::string(a->description) == "Description A" &&
            std::string(b->message) == "Draft for B","Switching or refreshing overwrote commit drafts");

        eg::Git git_a(root_a.string()), git_b(root_b.string());
        std::ofstream(root_a / "src/shared.txt",std::ios::app) << "unstaged extra\n";
        std::ofstream(root_a / "untracked.txt") << "untracked stash content\n";
        a->load(root_a.string()); settle(app); app.active = app.focus = a_id;
        auto before_stash_index = git_a.checked({"write-tree"});
        auto before_stash_b = git_b.checked({"status","--porcelain=v1","-z"});
        io.DisplaySize = {1080,720}; settle(app);
        ImGuiWindow* toolbar = nullptr;
        for (auto* window : GImGui->Windows)
            if (window->Active && std::string(window->Name).find("/toolbar_") != std::string::npos) toolbar=window;
        require(toolbar,"Toolbar missing");
        float stash_x = toolbar->Pos.x + 220 + 160 + 130 + 70 + 64 + 64 + 5*ImGui::GetStyle().ItemSpacing.x + 32;
        require(stash_x+32+2*ImGui::GetStyle().ItemSpacing.x+83+94 <= toolbar->ClipRect.Max.x,"Terminal is outside compact toolbar");
#ifndef _WIN32
        {
            auto mock_dir = base/"terminal-bin"; fs::create_directory(mock_dir);
            auto launcher = mock_dir/"xdg-terminal-exec";
            std::ofstream(launcher) << "#!/bin/sh\nprintf '%s' \"$1\" > \"$0.arg\"\npwd -P > \"$0.cwd\"\n";
            fs::permissions(launcher,fs::perms::owner_all);
            const char* path = getenv("PATH"); bool had_path = path != nullptr;
            std::string old_path = path ? path : "";
            setenv("PATH",(mock_dir.string()+":"+old_path).c_str(),1);
            auto cwd = fs::current_path();
            float terminal_x = stash_x+32+2*ImGui::GetStyle().ItemSpacing.x+83+47;
            io.AddMousePosEvent(terminal_x,toolbar->Pos.y+ImGui::GetStyle().WindowPadding.y+18); frame(app);
            io.AddMouseButtonEvent(0,true); frame(app); io.AddMouseButtonEvent(0,false); frame(app);
            if (had_path) setenv("PATH",old_path.c_str(),1); else unsetenv("PATH");
            auto output = launcher.string()+".cwd", argument = launcher.string()+".arg";
            auto wait_for_terminal = [&](const fs::path& expected) {
                std::string actual;
                for (int i=0;i<200;++i) {
                    std::ifstream in(output); std::getline(in,actual);
                    if (actual==expected.string()) break;
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                require(actual==expected.string(),"Terminal opened in the wrong repository directory");
                require(fs::current_path()==cwd,"Terminal changed the application's working directory");
            };
            wait_for_terminal(root_a);
            std::ifstream arg(argument); std::string value((std::istreambuf_iterator<char>(arg)),{});
            require(value=="--dir="+root_a.string(),"Default terminal did not receive the repository directory");
            fs::remove(output);
            fs::rename(launcher,mock_dir/"x-terminal-emulator");
            launcher = mock_dir/"x-terminal-emulator"; output=launcher.string()+".cwd";
            auto unusual = base/"终端 ' $(echo unsafe); directory"; fs::create_directory(unusual);
            setenv("PATH",mock_dir.c_str(),1);
            open_terminal(unusual.string());
            if (had_path) setenv("PATH",old_path.c_str(),1); else unsetenv("PATH");
            wait_for_terminal(unusual);
            fs::remove(launcher);
            setenv("PATH",mock_dir.c_str(),1);
            bool failed = false;
            try { open_terminal(root_a.string()); } catch (const std::exception&) { failed = true; }
            if (had_path) setenv("PATH",old_path.c_str(),1); else unsetenv("PATH");
            require(failed,"Missing terminal launcher did not report an error");
        }
#endif
        io.AddMousePosEvent(stash_x,toolbar->Pos.y+ImGui::GetStyle().WindowPadding.y+18); frame(app);
        io.AddMouseButtonEvent(0,true); frame(app); io.AddMouseButtonEvent(0,false); frame(app);
        app.active = app.focus = b_id; settle(app); io.DisplaySize = {1440,900}; frame(app);
        require(a->repo.stashes.size()==1 && a->repo.files.empty(),"Toolbar Stash did not save all changes");
        require(a->repo.stashes[0].subject.find("Draft for A")!=std::string::npos && !a->message[0] && std::string(a->description)=="Description A", "Toolbar Stash did not clear summary or damaged description");
        require(git_a.checked({"rev-parse","stash@{0}^2^{tree}"})==before_stash_index &&
                git_a.checked({"show","stash@{0}:src/shared.txt"}).find("unstaged extra")!=std::string::npos &&
                git_a.checked({"show","stash@{0}^3:untracked.txt"})=="untracked stash content\n" &&
                git_b.checked({"status","--porcelain=v1","-z"})==before_stash_b,"Toolbar Stash lost content or changed another repository");
        auto saved = a->repo.stashes.at(0);
        git_a.checked({"commit","--allow-empty","-m","Newer than stash base"});
        a->load(root_a.string()); settle(app);
        auto status_a = git_a.checked({"status","--porcelain=v1","-z"});
        auto status_b = git_b.checked({"status","--porcelain=v1","-z"});
        require(a->history_entries.size()==a->repo.commits.size()+1 && a->history_entries[1].id==saved.id &&
                a->history_entries[1].parents==std::vector<std::string>{saved.parent} &&
                a->history_entries[2].id==saved.parent && a->history_entries[0].id==a->repo.commits[0].id &&
                !saved.author.empty() && !saved.date.empty(),"Stash graph entry was not next to its base commit");
        snprintf(a->search,sizeof(a->search),"stash@{0}"); a->filter();
        require(a->matches==std::vector<int>{1},"Graph search omitted stash entry");
        app.active = app.focus = a_id; settle(app);
        ImGuiTable* stash_table = nullptr;
        for (auto* window : GImGui->Windows)
            if (window->Active && window->ParentWindow && std::string(window->ParentWindow->Name)=="Easy Git" &&
                std::string(window->Name).find("history_panel")!=std::string::npos)
                stash_table=GImGui->Tables.GetByKey(window->GetID("history"));
        require(stash_table,"Stash history table missing");
        io.AddMousePosEvent(stash_table->Columns[0].MinX+35,stash_table->RowPosY1+17); frame(app);
        io.AddMouseButtonEvent(0,true); frame(app); io.AddMouseButtonEvent(0,false); frame(app);
        app.active = app.focus = b_id; settle(app);
        require(a->stash_view && a->viewed_stash.id==saved.id && a->changed_files.size()==3,"Clicking graph stash did not open preview");
        a->search[0]=0; a->filter();
        snprintf(a->message,sizeof(a->message),"Draft for A");
        a->mutate("Stash",[](const eg::Git&) { throw std::runtime_error("Simulated stash failure"); },false,true);
        while (a->busy()) { frame(app); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
        require(std::string(a->message)=="Draft for A" && !a->error.empty(),"Failed stash cleared summary");
        a->error.clear();
        a->select_stash(saved); settle(app);
        require(a->stash_view && !a->workspace && a->pending_kind.empty() && a->changed_files.size() == 3,
            "Stash selection did not enter read-only file preview");
        a->select_file(*std::find_if(a->changed_files.begin(),a->changed_files.end(),[](const auto& file) { return file.path=="src/shared.txt"; }),false); settle(app);
        require(a->detail.find("changed 仓库 A") != std::string::npos && !b->stash_view,
            "Stash diff missing or crossed repository tabs");
        require(git_a.checked({"status","--porcelain=v1","-z"}) == status_a &&
            git_b.checked({"status","--porcelain=v1","-z"}) == status_b,"Stash selection applied changes");
        app.active = app.focus = a_id; settle(app);
        ImGuiWindow* stash_items=nullptr;
        for (auto* window : GImGui->Windows)
            if (window->Active && window->ParentWindow==sidebar && (!stash_items || window->Pos.y>stash_items->Pos.y)) stash_items=window;
        require(stash_items!=nullptr,"Stash sidebar list missing");
        for (int i=0;i<30;++i) frame(app);
        io.AddMousePosEvent(stash_items->Pos.x+40,stash_items->Pos.y+13); frame(app);
        for (int i=0;i<2;++i) {
            io.AddMouseButtonEvent(0,true); frame(app); io.AddMouseButtonEvent(0,false); frame(app);
        }
        settle(app);
        require(!git_a.checked({"diff","--name-only"}).empty() && fs::exists(root_a/"untracked.txt"),"Double-click did not apply stash contents");
        require(a->workspace && !a->stash_view && a->repo.stashes.size() == 1 &&
            git_b.checked({"status","--porcelain=v1","-z"}) == status_b,"Stash apply refresh or tab isolation failed");
        // Restore this fixture's staged state for the subsequent discard tests.
        git_a.checked({"read-tree",saved.id+"^2"}); a->load(root_a.string()); settle(app);
        a->select_commit(a->repo.commits.back()); settle(app);
        require(!a->stash_view && !a->workspace,"Commit selection retained stash mode");
        require(a->selected_commit != a->repo.head_id,"HEAD highlight fixture selected HEAD");
        auto head_background = ImGui::GetColorU32({mint.x,mint.y,mint.z,0.18f});
        bool head_highlighted = false;
        for (const auto* draw : ImGui::GetDrawData()->CmdLists)
            for (const auto& vertex : draw->VtxBuffer)
                if (vertex.col == head_background) head_highlighted = true;
        require(head_highlighted,"Selecting another commit hid the HEAD row highlight");

        // A branch beyond the loaded page must be selected and scrolled into view, even from a filtered diff.
        auto first = git_a.read_commit("HEAD");
        const auto navigation_history_size = a->repo.commits.size()+48;
        auto tree = git_a.checked({"rev-parse","HEAD^{tree}"}); tree.pop_back();
        auto head = first.id;
        for (int i = 0; i < 48; ++i) {
            head = git_a.checked({"commit-tree",tree,"-p",head,"-m","Navigation " + std::to_string(i)});
            head.pop_back();
        }
        git_a.checked({"update-ref","refs/heads/main",head});
        git_a.checked({"branch","old-local",first.id});
        git_a.checked({"update-ref","refs/remotes/origin/old-remote",first.id});
        a->limit = 5; a->load(root_a.string()); settle(app);
        require(a->repo.commits.size() == 5 && a->repo.more,"Navigation fixture was not paginated");
        auto reference = [&](const std::string& name) {
            auto f = std::find_if(a->repo.refs.begin(),a->repo.refs.end(),[&](const auto& ref) { return ref.full == name; });
            require(f != a->repo.refs.end(),"Missing navigation reference"); return *f;
        };
        snprintf(a->search,sizeof(a->search),"no matching commits"); a->filter(); a->show_diff = true;
        auto before_navigation = git_a.checked({"status","--porcelain=v1","-z"});
        a->navigate_ref(reference("refs/heads/old-local")); app.active = app.focus = b_id; settle(app);
        require(a->selected_commit == first.id && a->selected_ref == "refs/heads/old-local" && !a->show_diff &&
            !a->workspace && !a->search[0] && a->repo.commits.size() == navigation_history_size && b->selected_ref.empty(),
            "Branch navigation did not load/select the target or crossed repository tabs");
        app.active = app.focus = a_id; settle(app);
        bool scrolled = false;
        for (auto* window : ImGui::GetCurrentContext()->Windows)
            if (std::string(window->Name).find("history_panel") != std::string::npos && window->Scroll.y > 500) scrolled = true;
        require(scrolled && a->scroll_to_commit.empty(),"Branch target outside the viewport was not scrolled into view");
        a->select_workspace();
        a->navigate_ref(reference("refs/remotes/origin/old-remote")); settle(app);
        require(a->selected_ref == "refs/remotes/origin/old-remote" && a->selected_commit == first.id &&
            git_a.checked({"status","--porcelain=v1","-z"}) == before_navigation &&
            git_a.read_commit("HEAD").id == head,"Remote navigation changed HEAD or working files");

        a->select_workspace();
        std::ofstream(root_a / "src/shared.txt") << "discard me\n";
        a->load(root_a.string()); settle(app);
        auto discard_file = *std::find_if(a->repo.files.begin(),a->repo.files.end(),[](const auto& f) { return f.path == "src/shared.txt"; });
        a->select_file(discard_file,false); settle(app);
        a->mutate("Discard file",[discard_file](const eg::Git& git) { git.discard(discard_file); });
        app.active = app.focus = b_id; settle(app);
        require(a->show_diff && a->selected_staged && a->detail.find("discard me") == std::string::npos &&
            git_b.checked({"status","--porcelain=v1","-z"}) == status_b,"Discard preview refresh or repository isolation failed");

        fs::create_directories(root_a / "dir");
        for (const auto* name : {"alpha.txt","dir/a.txt","dir/b.txt","omega.txt"}) std::ofstream(root_a / name) << name << '\n';
        a->load(root_a.string()); settle(app); app.active = app.focus = a_id;
        auto index_of = [&](const std::string& path) {
            auto found = std::find_if(a->repo.files.begin(),a->repo.files.end(),[&](const auto& f) { return f.path == path; });
            require(found != a->repo.files.end(),"Missing selection test file"); return int(found-a->repo.files.begin());
        };
        a->pick_file(index_of("alpha.txt"),0,false,false);
        a->pick_file(index_of("dir/b.txt"),0,true,false);
        require(a->file_selection[0].size() == 2,"Ctrl click lost selection during an active preview");
        settle(app);
        require(a->selected_file == "dir/b.txt" && a->detail.find("dir/b.txt") != std::string::npos,"Queued preview did not follow latest selected file");
        a->pick_file(index_of("dir/b.txt"),0,true,false); settle(app);
        require(a->file_selection[0] == std::set<std::string>{"alpha.txt"},"Ctrl click did not toggle selection off");
        a->pick_file(index_of("alpha.txt"),0,false,false); settle(app);
        a->pick_file(index_of("omega.txt"),0,false,true); settle(app);
        require(a->file_selection[0].size() == 4,"Shift did not select the displayed range");
        a->pick_file(index_of("dir/a.txt"),0,false,true); settle(app);
        require(a->file_selection[0].size() == 2,"Shift did not contract the range from its original anchor");
        a->pick_file(index_of("omega.txt"),0,true,true); settle(app);
        require(a->file_selection[0].size() == 4,"Ctrl+Shift did not extend selection");
        a->pick_file(index_of("notes.txt"),1,false,false); settle(app);
        require(a->file_selection[0].empty() && a->file_selection[1].size() == 1,"Selection crossed staged/unstaged groups");
        a->tree_view = true; a->closed_folders[0].insert("dir/"); a->rebuild_visible_files();
        a->pick_file(index_of("alpha.txt"),0,false,false); settle(app);
        a->pick_file(index_of("omega.txt"),0,false,true); settle(app);
        require(a->file_selection[0] == std::set<std::string>{"alpha.txt","omega.txt"},"Tree range selected files in a collapsed folder");
        a->closed_folders[0].clear(); a->rebuild_visible_files();
        a->pick_file(index_of("alpha.txt"),0,false,false); settle(app);
        a->pick_file(index_of("dir/b.txt"),0,false,true); settle(app);
        require(a->file_selection[0] == std::set<std::string>{"dir/b.txt","alpha.txt"},"Tree range used path order instead of displayed folder-first order");
        snprintf(a->file_search,sizeof(a->file_search),"dir/"); a->rebuild_file_lists();
        require(a->file_selection[0] == std::set<std::string>{"dir/b.txt"} && a->selection_anchor[0].empty(),"Filtering retained hidden selected files or anchor");
        a->file_search[0] = 0; a->tree_view = false; a->rebuild_file_lists();
        a->pick_file(index_of("alpha.txt"),0,false,false); settle(app);
        a->pick_file(index_of("omega.txt"),0,false,true); settle(app);
        a->change_files(a->chosen_files(0),false); app.active = app.focus = b_id; settle(app);
        require(git_a.checked({"diff","--cached","--name-only"}).find("omega.txt") != std::string::npos &&
            git_b.checked({"status","--porcelain=v1","-z"}) == status_b,"Batch stage lost files or crossed repository tabs");
        a->pick_file(index_of("alpha.txt"),1,false,false); settle(app);
        a->pick_file(index_of("dir/a.txt"),1,true,false); settle(app);
        a->change_files(a->chosen_files(1),true); settle(app);
        require(git_a.checked({"diff","--cached","--name-only"}).find("alpha.txt") == std::string::npos &&
            git_a.checked({"diff","--cached","--name-only"}).find("dir/b.txt") != std::string::npos,"Batch unstage changed files outside the selection");
        a->pick_file(index_of("alpha.txt"),0,false,false); settle(app);
        a->pick_file(index_of("dir/a.txt"),0,true,false); settle(app);
        a->request_discard(a->chosen_files(0));
        require(a->pending_files.size() == 2 && a->pending_kind == "discard files","Discard confirmation did not capture selection");
        auto discard_selection = a->pending_files; a->pending_kind.clear();
        a->mutate("Discard selected files",[discard_selection](const eg::Git& git) { git.discard_files(discard_selection); }); settle(app);
        require(!fs::exists(root_a / "alpha.txt") && !fs::exists(root_a / "dir/a.txt") && fs::exists(root_a / "dir/b.txt"),"Batch discard removed files outside the selection");

        app.open_repository((root_a / "src").string()); settle(app);
        require(app.tabs.size() == 2 && app.active == a_id && std::string(a->message) == "Draft for A",
            "Opening a repository subfolder duplicated the tab or discarded its state");
        app.request_close(a_id);
        require(app.pending_close == a_id && app.tabs.size() == 2,"Closing a tab silently lost its draft");
        app.pending_close = 0; a->message[0] = a->description[0] = 0; app.request_close(a_id);
        require(app.tabs.size() == 1 && app.find(b_id) == b && std::string(b->message) == "Draft for B","Closing A damaged B");

        auto stop = b->cancel;
#ifdef _WIN32
        // No sleep.exe on Windows; a short ping wait keeps the job busy for a moment.
        b->launch("Background read",[stop] { eg::run_process({"cmd","/c","ping","-n","2","127.0.0.1"},stop); return JobResult{}; });
#else
        b->launch("Background read",[stop] { eg::run_process({"sleep","0.1"},stop); return JobResult{}; });
#endif
        app.request_close(b_id);
        require(app.tabs.size() == 1 && b->busy(),"Closed a repository while its operation was active");
        settle(app);
        std::cout << "PASS: independent tabs/drafts/selections, background operations, commit/stash files, stash apply isolation, diff numbering, duplicate roots, close protection\n";
        app.settings.light = true; theme(true); app.settings.ai.model = "persisted-test-model";
        app.shutdown();
        App restored; restored.initialize(app.config_path); settle(restored);
        require(restored.settings.light && light_theme && restored.settings.ai.model == "persisted-test-model" &&
            restored.tabs.size() == 1 && restored.tabs[0]->repo.root == root_b.string(),"Theme/settings/open repositories did not survive restart or a closed repository reopened");
        auto settings_button = [&](float x) {
            auto* modal = ImGui::FindWindowByName("Settings"); require(modal && modal->Active,"Settings did not open");
            auto& style = ImGui::GetStyle();
            float save_width = ImGui::CalcTextSize("Save settings").x + 2*style.FramePadding.x;
            float button_x = style.WindowPadding.x + (x == 60 ? save_width/2 :
                save_width + style.ItemSpacing.x + (ImGui::CalcTextSize("Cancel").x + 2*style.FramePadding.x)/2);
            io.AddMousePosEvent(modal->Pos.x+button_x,modal->Pos.y+modal->Size.y-40); frame(restored);
            io.AddMouseButtonEvent(0,true); frame(restored);
            io.AddMouseButtonEvent(0,false); frame(restored); frame(restored);
            if (ImGui::FindWindowByName("Settings")->Active)
                throw std::runtime_error(std::string("Settings button did not close the dialog: ") + (x == 60 ? "Save. " : "Cancel. ") + restored.config_error);
        };
        restored.settings_open = true; frame(restored); frame(restored);
        eg::select_ai_provider(restored.settings_draft,eg::ai_presets()[1]);
        restored.settings_draft.ai.model = "cancelled-model";
        restored.settings_draft.ui_font = "/cancelled.ttf";
        restored.settings_draft.ui_font_size = 20; restored.settings_draft.diff_font_size = 24;
        settings_button(165); // Cancel must discard all profile edits, including switched-away ones.
        require(restored.settings.ui_font_size==16 && restored.settings.diff_font_size==14,"Cancel changed font sizes");
        require(restored.settings.ui_font.empty(),"Cancel changed the font setting");
        require(restored.settings.ai.provider == "DeepSeek" && !restored.settings.ai_profiles.count("Kimi"),"Cancel changed saved provider settings");
        restored.settings_open = true; frame(restored); frame(restored);
        require(restored.settings_draft.ai.provider == "DeepSeek" && !restored.settings_draft.ai_profiles.count("Kimi"),"Reopening settings retained cancelled edits");
        eg::select_ai_provider(restored.settings_draft,eg::ai_presets()[1]);
        restored.settings_draft.ai.model = "saved-kimi-model";
        auto fonts = installed_fonts();
        require(std::all_of(fonts.begin(),fonts.end(),[](const auto& path) { return usable_font(fs::u8path(path)); }),"Font list contains unusable files");
        auto font_copy = base/fs::u8path("字体")/"font.ttf";
        if (!fonts.empty()) {
            fs::create_directories(font_copy.parent_path());
            fs::copy_file(fs::u8path(fonts.front()),font_copy);
        }
        restored.settings_draft.ui_font = font_copy.u8string();
        restored.settings_draft.diff_font = restored.settings_draft.ui_font;
        restored.settings_draft.ui_font_size = 18; restored.settings_draft.diff_font_size = 20;
        eg::select_ai_provider(restored.settings_draft,eg::ai_presets()[0]);
        settings_button(60);
        auto saved_config = eg::read_settings(restored.config_path);
        require(!restored.fonts_pending && ui_font_scale==18/16.0f && diff_font_scale==20/14.0f &&
            io.FontDefault==body_font && body_font!=mono_font,"Saved fonts were not applied immediately");
        require(saved_config.ui_font_size==18 && saved_config.diff_font_size==20,"Font sizes were not saved");
        require(saved_config.ui_font==restored.settings_draft.ui_font && saved_config.diff_font==saved_config.ui_font,"Font choices were not saved");
        std::ofstream(base/"invalid.ttf") << "not a font";
        require(!usable_font(base/"invalid.ttf") && !usable_font(base/"missing.ttf"),"Invalid or missing font accepted");
        require(saved_config.ai.model == "persisted-test-model" && saved_config.ai_profiles.at("Kimi").model == "saved-kimi-model", "Save settings lost a switched-away profile");
        restored.settings_open = true; frame(restored); frame(restored);
        restored.settings_draft.ui_font.clear(); restored.settings_draft.diff_font.clear();
        restored.settings_draft.ui_font_size=16; restored.settings_draft.diff_font_size=14;
        settings_button(60);
        require(ui_font_scale==1 && diff_font_scale==1 && !restored.fonts_pending,"Restoring default fonts did not apply immediately");
        restored.settings_open = true; frame(restored); frame(restored);
        eg::add_ai_model(restored.settings_draft,"Cancelled model");
        settings_button(165);
        require(!eg::read_settings(restored.config_path).ai_profiles.count("Cancelled model"),"Cancel saved a newly added model");
        restored.settings_open = true; frame(restored); frame(restored);
        eg::add_ai_model(restored.settings_draft,"Work Claude");
        restored.settings_draft.ai.format = "Anthropic";
        restored.settings_draft.ai.model = "saved-claude";
        settings_button(60);
        saved_config = eg::read_settings(restored.config_path);
        require(saved_config.ai.provider == "Work Claude" && saved_config.ai.format == "Anthropic","Save lost custom model or request format");
        restored.settings_open = true; frame(restored); frame(restored);
        eg::delete_ai_model(restored.settings_draft,"Work Claude");
        settings_button(165);
        require(restored.settings.ai.provider == "Work Claude" && eg::read_settings(restored.config_path).ai_profiles.count("Work Claude"),"Cancel did not undo custom model deletion");
        restored.settings_open = true; frame(restored); frame(restored);
        eg::delete_ai_model(restored.settings_draft,"Work Claude");
        settings_button(60);
        saved_config = eg::read_settings(restored.config_path);
        require(saved_config.ai.provider == "DeepSeek" && !saved_config.ai_profiles.count("Work Claude"),"Save did not persist custom model deletion");
        RepoTab editor;
        eg::Conflict text_conflict;
        text_conflict.exists = text_conflict.has_ours = text_conflict.has_theirs = true;
        text_conflict.working = "before\n<<<<<<< HEAD\nours one\nours two\n||||||| base\nbase\n=======\ntheirs one\ntheirs two\n>>>>>>> side\nafter\n<<<<<<< HEAD\nleft\n=======\nright\n>>>>>>> side\n";
        editor.begin_conflict(text_conflict);
        require(editor.conflict_blocks.size() == 2 && !editor.can_save_conflict(),"Conflict editor did not parse diff3/multiple blocks");
        editor.toggle_conflict_line(0,1);
        editor.toggle_conflict_line(1,0);
        require(std::string(editor.resolution.data()).rfind("before\nours two\ntheirs one\nafter\n",0)==0 &&
                !editor.can_save_conflict(),"Line selections did not update output while keeping the other block unresolved");
        editor.conflict_number=1; editor.take_conflict_block(1);
        require(editor.can_save_conflict(),"Save did not enable after resolving both blocks");
        editor.conflict_number=0; editor.toggle_conflict_line(0,1);
        require(std::string(editor.resolution.data())=="before\ntheirs one\nafter\nright\n","Revisiting a block lost the other block's choice");
        editor.undo_conflict_choice();
        require(std::string(editor.resolution.data())=="before\nours two\ntheirs one\nafter\nright\n","Undo did not restore the line choice");
        editor.undo_conflict_choice();
        require(!editor.can_save_conflict(),"Undo did not restore the unresolved block");
        editor.edit_conflict(0,[&] { editor.conflict_choices[0].incoming_first = true; });
        editor.conflict_number=1; editor.take_conflict_block(2);
        require(std::string(editor.resolution.data())=="before\ntheirs one\nours two\nafter\nleft\nright\n",
                "Changing one block's line order affected another block");
        text_conflict.has_theirs=false;
        editor.begin_conflict(text_conflict); editor.take_conflict_file(1);
        require(editor.conflict_deletes_file() && editor.can_save_conflict(),"Whole incoming deletion was not previewed");
        editor.undo_conflict_choice();
        require(!editor.can_save_conflict(),"Undo did not restore the merge after selecting a whole version");
        editor.set_detail("diff --git a/file b/file\n@@ -1,2 +1,2 @@\n-old\n+new\n same\n");
        editor.pick_line(2,false,false);
        require(editor.selected_lines.size() == 2,"Selecting old line did not include replacement");
        editor.pick_line(3,false,true);
        require(editor.selected_lines.size() == 2,"Shift did not select changed diff lines");
        editor.pick_line(2,true,false);
        require(editor.selected_lines.empty(),"Ctrl did not toggle both replacement lines");
        editor.pick_line(3,true,false);
        require(editor.selected_lines.size() == 2,"Selecting new line did not include old line");
        editor.set_detail("refreshed"); require(editor.selected_lines.empty(),"Diff refresh retained stale line selections");
        auto* partial = restored.tabs[0].get();
        std::string original; for (int i=0;i<30;++i) original += "line " + std::to_string(i) + "\n";
        std::ofstream(root_b / "partial.txt") << original; git_b.stage({"partial.txt"}); git_b.commit("Partial UI base");
        auto modified = original; modified.replace(modified.find("line 1\n"),7,"FIRST\n"); modified.replace(modified.find("line 28\n"),8,"LAST\n");
        std::ofstream(root_b / "partial.txt") << modified; git_b.stage({"partial.txt"});
        partial->load(root_b.string()); settle(restored); partial->select_workspace();
        auto preview_partial = [&](bool staged) {
            auto f = *std::find_if(partial->repo.files.begin(),partial->repo.files.end(),[](const auto& file) { return file.path == "partial.txt"; });
            partial->select_file(f,staged); settle(restored);
        };
        auto first_hunk = [&] {
            for (int i=0;i<int(partial->detail_lines.size());++i) if (partial->detail_lines[i].text.rfind("@@ ",0)==0) return i;
            throw std::runtime_error("No partial diff hunk");
        };
        preview_partial(true); partial->stage_hunk(first_hunk()); settle(restored);
        auto index_content = original; index_content.replace(index_content.find("line 28\n"),8,"LAST\n");
        require(git_b.checked({"show",":partial.txt"})==index_content,"Unstage hunk affected the other staged hunk");
        preview_partial(false); auto chosen_lines = partial->hunk_lines(first_hunk());
        partial->request_discard_lines(chosen_lines,true); frame(restored); frame(restored);
        require(partial->pending_kind=="discard hunk" && partial->pending_diff_lines.size()==2,"Discard hunk confirmation lost selection");
        auto confirm_discard = [&](bool confirm) {
            auto* modal = ImGui::FindWindowByName("Confirm Git operation"); require(modal && modal->Active,"Discard confirmation missing");
            auto& style = ImGui::GetStyle();
            float confirm_width = ImGui::CalcTextSize("Confirm").x + 2*style.FramePadding.x;
            float x = style.WindowPadding.x + (confirm ? confirm_width/2 :
                confirm_width + style.ItemSpacing.x + (ImGui::CalcTextSize("Cancel").x + 2*style.FramePadding.x)/2);
            io.AddMousePosEvent(modal->Pos.x+x,modal->Pos.y+modal->Size.y-style.WindowPadding.y-ImGui::GetFrameHeight()/2); frame(restored);
            io.AddMouseButtonEvent(0,true); frame(restored); io.AddMouseButtonEvent(0,false); frame(restored); frame(restored);
            require(partial->pending_kind.empty(),"Discard dialog button did not close confirmation"); settle(restored);
        };
        confirm_discard(false);
        require(git_b.checked({"diff","--","partial.txt"}).find("FIRST")!=std::string::npos,"Cancel discarded working edits");
        partial->request_discard_lines({chosen_lines.back()}); frame(restored); frame(restored);
        require(partial->pending_diff_lines.size()==2,"Discard single replacement line did not confirm both sides");
        confirm_discard(true);
        require(git_b.checked({"diff","--","partial.txt"}).empty() && git_b.checked({"show",":partial.txt"})==index_content,"Discard hunk changed staged content or kept discarded edits");
        std::ofstream(root_b / "action.txt") << "stage without selecting\n";
        partial->load(root_b.string()); settle(restored); partial->select_workspace();
        auto index_before_action = git_b.checked({"write-tree"});
        auto click_file_action = [&](bool staged,bool all) {
            partial->clear_file_selection();
            auto draw = [&] {
                ImGui::NewFrame(); ImGui::SetNextWindowPos({20,20}); ImGui::SetNextWindowSize({420,320});
                ImGui::Begin("File action regression",nullptr,ImGuiWindowFlags_NoSavedSettings);
                auto pos = ImGui::GetCursorScreenPos(); float width = ImGui::GetContentRegionAvail().x;
                ImVec2 target{pos.x+width-(all ? 71.0f : 36.0f),pos.y+15};
                if (all) partial->file_group(staged ? 1 : 0,240);
                else {
                    auto found = std::find_if(partial->repo.files.begin(),partial->repo.files.end(),[](const auto& f) { return f.path == "action.txt"; });
                    require(found != partial->repo.files.end(),"Missing direct action file");
                    partial->file_row(int(found-partial->repo.files.begin()),staged ? 1 : 0);
                }
                ImGui::Dummy({0,1}); ImGui::End(); render(); return target;
            };
            auto target = draw(); draw();
            io.AddMousePosEvent(target.x,target.y); draw(); draw();
            io.AddMouseButtonEvent(0,true); draw(); draw(); draw(); // Keep the button held across frames.
            io.AddMouseButtonEvent(0,false); draw();
            require(partial->busy(),"Unselected file action did not execute after mouse release");
            require(partial->file_selection[0].empty() && partial->file_selection[1].empty(),"Direct action unexpectedly selected a file");
            settle(restored);
        };
        click_file_action(false,false);
        require(git_b.checked({"show",":action.txt"})=="stage without selecting\n","Direct Stage File failed");
        click_file_action(true,false);
        require(git_b.checked({"write-tree"})==index_before_action,"Direct Unstage changed unrelated staged files");
        click_file_action(false,true);
        require(git_b.checked({"diff","--name-only"}).empty() && git_b.checked({"ls-files","--others","--exclude-standard"}).empty(),"Stage All without selection failed");
        click_file_action(true,true);
        require(git_b.checked({"diff","--cached","--name-only"}).empty(),"Unstage All without selection failed");
        git_b.stage({"partial.txt"});
        auto staged_before_discard = git_b.checked({"write-tree"});
        partial->load(root_b.string()); settle(restored); partial->select_workspace();
        snprintf(partial->file_search,sizeof(partial->file_search),"action.txt"); partial->rebuild_file_lists();
        auto all_unstaged = partial->discard_targets();
        require(all_unstaged.size() > partial->file_lists[0].size(),"Discard All omitted files hidden by the filter");
        partial->file_selection[1].insert("partial.txt");
        require(partial->discard_targets().empty(),"Selecting a staged file enabled Discard All");
        partial->clear_file_selection(); partial->file_selection[0].insert("action.txt");
        require(partial->discard_targets().size()==1 && partial->discard_targets()[0].path=="action.txt","Selected discard included other files");
        partial->clear_file_selection();
        auto click_discard_control = [&] {
            auto draw = [&] {
                ImGui::NewFrame(); ImGui::SetNextWindowPos({20,20}); ImGui::SetNextWindowSize({500,200});
                ImGui::Begin("Discard control regression",nullptr,ImGuiWindowFlags_NoSavedSettings);
                auto pos = ImGui::GetCursorScreenPos(); partial->file_controls();
                ImGui::Dummy({0,1}); ImGui::End(); render(); return ImVec2(pos.x+32,pos.y+14);
            };
            auto target=draw(); draw(); io.AddMousePosEvent(target.x,target.y); draw(); draw();
            io.AddMouseButtonEvent(0,true); draw(); io.AddMouseButtonEvent(0,false); draw();
            frame(restored); frame(restored);
            require(partial->pending_kind=="discard files" && partial->pending_discard_all && partial->pending_files.size()==all_unstaged.size(),"Unselected Discard did not confirm all unstaged files");
        };
        click_discard_control(); confirm_discard(false);
        require(fs::exists(root_b/"action.txt"),"Cancel Discard All removed a file");
        click_discard_control(); confirm_discard(true);
        require(!fs::exists(root_b/"action.txt") && git_b.checked({"diff","--name-only"}).empty() && git_b.checked({"write-tree"})==staged_before_discard,"Discard All changed staged content or kept unstaged files");
        partial->file_search[0]=0; partial->rebuild_file_lists();
        require(partial->discard_targets().empty(),"Discard was available without unstaged files");
        preview_partial(true); partial->file_selection[1].insert("partial.txt"); partial->selection_anchor[1]="partial.txt";
        auto selected_hunk=partial->hunk_lines(first_hunk()); partial->selected_lines.insert(selected_hunk.begin(),selected_hunk.end());
        ImGuiWindow* history_window=nullptr;
        for (auto* window : GImGui->Windows)
            if (window->Active && window->ParentWindow && std::string(window->ParentWindow->Name)=="Easy Git" &&
                std::string(window->Name).find("history_panel")!=std::string::npos) history_window=window;
        require(history_window,"Diff panel missing");
        io.AddMousePosEvent(history_window->Pos.x+60,history_window->Pos.y+30); frame(restored);
        io.AddMouseButtonEvent(0,true); frame(restored); io.AddMouseButtonEvent(0,false); frame(restored); frame(restored);
        require(!partial->show_diff && !partial->has_file_selection() && partial->selected_file.empty() && partial->selection_anchor[1].empty() && partial->selected_lines.empty(),"Commit graph button retained file selection");
        preview_partial(true);
        partial->mutate("Delayed preview",[](const eg::Git&) { std::this_thread::sleep_for(std::chrono::milliseconds(30)); });
        partial->return_to_graph(); settle(restored);
        require(!partial->show_diff && !partial->has_file_selection() && partial->selected_file.empty(),"Background refresh restored selection after returning to graph");
        auto watched_index = git_b.checked({"show",":partial.txt"});
        std::ofstream(root_b/"partial.txt") << watched_index << "external one\n";
        partial->load(root_b.string()); settle(restored); preview_partial(false);
        partial->pick_line(partial->hunk_lines(first_hunk()).back(),false,false);
        double monitor_time = 0;
        auto refresh_external = [&] {
            monitor_time += 2; partial->monitor_repository(monitor_time);
            require(!partial->busy(),"Silent monitor disabled repository actions");
            if (partial->monitor_job.valid()) partial->monitor_job.wait();
            partial->monitor_repository(monitor_time); settle(restored);
        };
        std::ofstream(root_b/"partial.txt") << watched_index << "external two\n";
        refresh_external();
        require(partial->detail.find("+external two")!=std::string::npos && partial->detail.find("+external one")==std::string::npos &&
                partial->selected_lines.empty() && git_b.checked({"show",":partial.txt"})==watched_index,"External save did not refresh diff safely");
        std::ofstream(root_b/"replacement.tmp") << watched_index << "external six\n";
        fs::rename(root_b/"replacement.tmp",root_b/"partial.txt"); refresh_external();
        require(partial->detail.find("+external six")!=std::string::npos,"Atomic editor save was not detected");
        fs::remove(root_b/"partial.txt"); refresh_external();
        require(partial->detail.find("deleted file mode")!=std::string::npos,"External file deletion was not reflected");
        std::ofstream(root_b/"partial.txt") << watched_index; refresh_external();
        require(partial->detail.empty() && partial->show_diff && partial->selected_file=="partial.txt","External restore left a stale diff or lost preview");
        std::ofstream(root_b/"partial.txt") << watched_index << "external new\n"; refresh_external();
        require(partial->detail.find("+external new")!=std::string::npos,"Preview stopped watching after file became clean");
        std::ofstream(root_b/"partial.txt") << watched_index << "external end\n";
        monitor_time += 2; partial->monitor_repository(monitor_time); partial->return_to_graph();
        if (partial->monitor_job.valid()) partial->monitor_job.wait();
        partial->monitor_repository(monitor_time); settle(restored);
        require(!partial->show_diff && partial->selected_file.empty() && partial->detail.empty(),"External refresh reopened a closed preview");
        preview_partial(true); auto staged_preview=partial->detail;
        std::ofstream(root_b/"partial.txt") << watched_index << "unstaged only\n"; refresh_external();
        require(partial->detail==staged_preview && partial->selected_staged,"Working-tree edit replaced a staged diff");
        snprintf(restored.tabs[0]->message,sizeof(restored.tabs[0]->message),"Keep existing draft");
        restored.tabs[0]->generate_message();
        while (restored.busy()) { frame(restored); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
        require(std::string(restored.tabs[0]->message) == "Keep existing draft" && !restored.tabs[0]->error.empty(),"Failed AI request overwrote draft");
        restored.tabs[0]->error.clear(); frame(restored);
        {
            App switching;
            switching.open_repository(root_a.string()); switching.open_repository(root_b.string()); settle(switching);
            auto& first = *switching.tabs[0];
            std::promise<JobResult> blocked;
            first.job = blocked.get_future();
            std::ofstream(root_a/"switch-refresh.txt") << "pending refresh\n";
            switching.active = switching.focus = first.id; frame(switching); frame(switching); frame(switching);
            require(switching.pending_refresh==first.id,"Switch during a busy task lost its pending refresh");
            blocked.set_value(JobResult{}); settle(switching);
            require(!switching.pending_refresh && std::any_of(first.repo.files.begin(),first.repo.files.end(),[](const auto& f) { return f.path=="switch-refresh.txt"; }),"Deferred switch refresh did not run");
            switching.refresh_switched_repository();
            require(!switching.busy(),"Refresh repeated without switching repositories");
            switching.shutdown();
        }
        {
            RepoTab history_tab; history_tab.repo=eg::Git(root_b.string()).load();
            auto wait_history = [&] {
                auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
                while (history_tab.busy()) {
                    history_tab.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    require(std::chrono::steady_clock::now()<deadline,"File history did not finish");
                }
                require(history_tab.history_error.empty(),history_tab.history_error.c_str());
            };
            history_tab.show_diff=true; history_tab.selected_file="kept preview"; history_tab.set_detail("kept diff");
            snprintf(history_tab.message,sizeof(history_tab.message),"kept draft");
            history_tab.open_file_history({"src/shared.txt"},0); wait_history();
            require(history_tab.history_open && !history_tab.file_revisions.empty() && history_tab.history_selected==0 && !history_tab.history_patch.empty(),"File history did not open with its first diff");
            history_tab.select_file_revision(int(history_tab.file_revisions.size())-1); wait_history();
            require(history_tab.selected_file=="kept preview" && history_tab.detail=="kept diff" && std::string(history_tab.message)=="kept draft","History browsing replaced the workspace preview or draft");
            history_tab.viewed_commit=history_tab.file_revisions.back().commit;
            history_tab.open_file_history(history_tab.file_revisions.back().file,2); wait_history();
            require(history_tab.history_base==history_tab.viewed_commit.id,"Committed file history used HEAD instead of the selected commit");
            history_tab.open_file_history({"no-history.txt"},1); wait_history();
            require(history_tab.file_revisions.empty() && history_tab.history_selected==-1,"New file did not show empty history");
        }
        {
            RepoTab watched; eg::Git git(root_a.string()); watched.repo=git.load(); watched.next_fetch_at=1e30;
            watched.status="Keep status"; snprintf(watched.message,sizeof(watched.message),"Keep draft");
            auto check = [&](double now) {
                watched.monitor_repository(now);
                require(!watched.busy() && watched.ready(),"Silent monitoring disabled repository actions");
                if (watched.monitor_job.valid()) watched.monitor_job.wait();
                watched.monitor_repository(now);
                require(watched.status=="Keep status" && watched.error.empty() && std::string(watched.message)=="Keep draft","Monitor changed status, errors or draft");
            };
            check(0); auto branch=watched.repo.branch; watched.repo.branch="unchanged sentinel";
            check(0.5); require(!watched.monitor_job.valid(),"Monitor ran more than once per second");
            check(1); require(watched.repo.branch=="unchanged sentinel","Unchanged state was reloaded"); watched.repo.branch=branch;
            std::ofstream(root_a/"silent-monitor.txt") << "one\n"; check(2);
            require(std::any_of(watched.repo.files.begin(),watched.repo.files.end(),[](const auto& f) { return f.path=="silent-monitor.txt";}),"Silent monitor missed untracked files");
            git.stage({"silent-monitor.txt"}); check(3);
            watched.show_diff=true; watched.selected_staged=true; watched.selected_file="silent-monitor.txt";
            watched.file_selection[1].insert("silent-monitor.txt");
            std::ofstream(root_a/"silent-monitor.txt") << "two\n"; git.stage({"silent-monitor.txt"}); check(4);
            require(watched.detail.find("+two")!=std::string::npos && watched.file_selection[1].count("silent-monitor.txt"),"Silent staged diff did not update or lost selection");
            git.checked({"commit","--allow-empty","-m","Silent external commit"}); git.checked({"tag","silent-monitor-tag"}); check(5);
            require(watched.repo.commits.front().subject=="Silent external commit" && std::any_of(watched.repo.refs.begin(),watched.repo.refs.end(),[](const auto& r) { return r.name=="silent-monitor-tag";}),"Monitor missed external commits or tags");
            std::ofstream(root_a/"silent-stash.txt") << "older\n"; git.save_stash("silent older");
            std::ofstream(root_a/"silent-stash.txt") << "newer\n"; git.save_stash("silent newer"); check(6);
            auto count=watched.repo.stashes.size(); require(count>=2,"Monitor missed stashes");
            git.checked({"stash","drop","stash@{1}"}); check(7);
            require(watched.repo.stashes.size()==count-1,"Monitor missed dropping an older stash");
            watched.pending_kind="confirmation"; watched.monitor_repository(8);
            require(!watched.monitor_job.valid(),"Monitor ignored confirmation dialog"); watched.pending_kind.clear();
            watched.monitor_repository(9); watched.load(watched.repo.root,true);
            while(watched.busy()) { watched.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
            watched.repo.branch="newer result";
            if(watched.monitor_job.valid()) watched.monitor_job.wait(); watched.monitor_repository(9);
            require(watched.repo.branch=="newer result","Old monitor result overwrote a newer operation");
            watched.status="Keep status"; watched.repo.root=(base/"missing-repository").string(); check(10);
            require(watched.repo.branch=="newer result","Failed background check altered the view");
        }
        {
            auto source=base/"fetch-source"; fs::create_directory(source); eg::Git upstream(source.string());
            upstream.checked({"init","--initial-branch=main"}); upstream.checked({"config","user.name","Fetch Test"});
            upstream.checked({"config","user.email","fetch@example.invalid"}); upstream.checked({"config","commit.gpgsign","false"});
            std::ofstream(source/"file.txt") << "initial\n"; upstream.stage({"file.txt"}); upstream.commit("Initial");
            auto local=base/"silent-fetch"; eg::Git::clone(source.string(),local.string()); eg::Git git(local.string());
            RepoTab tab; tab.repo=git.load(); tab.status="Keep status";
            snprintf(tab.message,sizeof(tab.message),"Keep draft"); tab.show_diff=true; tab.selected_file="file.txt"; tab.set_detail("Keep preview");
            auto old=git.checked({"rev-parse","origin/main"});
            upstream.checked({"commit","--allow-empty","-m","Remote advance"}); auto tip=upstream.checked({"rev-parse","HEAD"});
            tab.silent_fetch(0);
            require(tab.fetch_job.valid() && !tab.busy() && tab.ready(),"Silent fetch blocked repository actions");
            tab.fetch_job.wait(); tab.silent_fetch(0);
            require(git.checked({"rev-parse","origin/main"})==tip && git.checked({"rev-parse","HEAD"})==old,"Silent fetch failed or changed the local branch");
            require(tab.status=="Keep status" && tab.error.empty() && std::string(tab.message)=="Keep draft" && tab.detail=="Keep preview","Silent fetch altered status or draft/preview");
            tab.monitor_repository(1); tab.monitor_job.wait(); tab.monitor_repository(1);
            require(std::any_of(tab.repo.refs.begin(),tab.repo.refs.end(),[&](const auto& ref) { return ref.full=="refs/remotes/origin/main" && ref.id==tip.substr(0,tip.size()-1); }),"Monitor did not display fetched refs");
            tab.silent_fetch(299); require(!tab.fetch_job.valid(),"Silent fetch ignored its five-minute interval");
            upstream.checked({"commit","--allow-empty","-m","Second advance"}); tip=upstream.checked({"rev-parse","HEAD"});
            tab.silent_fetch(300); tab.fetch_job.wait(); tab.silent_fetch(300);
            require(git.checked({"rev-parse","origin/main"})==tip,"Scheduled fetch did not run again");
            git.checked({"remote","set-url","origin",(base/"missing-remote").string()});
            tab.silent_fetch(600); tab.fetch_job.wait(); tab.silent_fetch(600);
            require(tab.error.empty() && tab.status=="Keep status","Failed silent fetch opened an error or changed status");
            tab.silent_fetch(601); require(!tab.fetch_job.valid(),"Failed fetch retried too quickly");
            tab.pending_kind="confirmation"; tab.silent_fetch(900); require(!tab.fetch_job.valid(),"Fetch started during confirmation");
        }
        {
            auto path = base/"conflict editor";
            fs::create_directory(path);
            eg::Git git(path.string());
            git.checked({"init","--initial-branch=main"});
            git.checked({"config","user.name","Conflict Test"});
            git.checked({"config","user.email","conflict@example.invalid"});
            git.checked({"config","commit.gpgsign","false"});
            auto commit_file = [&](const char* text) {
                std::ofstream(path/"file.txt") << text << '\n';
                git.stage({"file.txt"}); git.commit(text);
            };
            commit_file("base"); git.checked({"switch","-c","topic"}); commit_file("incoming");
            git.checked({"switch","main"}); commit_file("current");
            require(git.run({"merge","topic"}).code!=0,"Merge fixture did not conflict");
            restored.open_repository(path.string());
            io.DisplaySize = {1080,720}; settle(restored);
            auto* tab = restored.find(restored.active);
            require(tab && tab->repo.operation=="merge" && tab->file_lists[0].empty() && tab->file_lists[1].empty(),
                    "Conflict appeared in a normal staging list");
            ImGuiWindow* list = nullptr;
            for (auto* window : GImGui->Windows)
                if (window->Active && std::string(window->Name).find("/conflicts_")!=std::string::npos) list = window;
            require(list,"Conflicted files list did not appear");
            io.AddMousePosEvent(list->Pos.x+30,list->Pos.y+13); frame(restored);
            io.AddMouseButtonEvent(1,true); frame(restored);
            io.AddMouseButtonEvent(1,false); frame(restored); frame(restored); frame(restored);
            require(!GImGui->OpenPopupStack.empty() && GImGui->OpenPopupStack.back().Window,"Conflict file menu did not open");
            auto* menu = GImGui->OpenPopupStack.back().Window;
            io.AddMousePosEvent(menu->Pos.x+menu->WindowPadding.x+20,menu->Pos.y+menu->WindowPadding.y+2.5f*menu->FontRefSize+16);
            frame(restored);
            io.AddMouseButtonEvent(0,true); frame(restored);
            io.AddMouseButtonEvent(0,false); settle(restored);
            auto* modal = ImGui::FindWindowByName("Resolve conflict");
            require(modal && modal->Active && tab->whole_conflict_side==1 && std::string(tab->resolution.data())=="incoming\n" &&
                    !git.checked({"ls-files","-u"}).empty(),"Take Incoming did not preview the version before saving");
            ImGui::ActivateItemByID(modal->GetID("Save and mark resolved"));
            settle(restored);
            require(!tab->conflict_open && tab->conflict_error.empty() && git.checked({"ls-files","-u"}).empty() &&
                    git.checked({"show",":file.txt"})=="incoming\n" && git.operation_in_progress()=="merge",
                    "Saving the incoming version did not stage it and leave the merge ready to continue");
        }
        restored.shutdown(); ImGui::DestroyContext(); eg::remove_tree(base); return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        app.shutdown(); ImGui::DestroyContext(); eg::remove_tree(base); return 1;
    }
}
