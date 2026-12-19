#include "game/Leaderboard.hpp"
#include "game/RaceCamera.hpp"
#include "assets/Resources.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <unistd.h>

namespace {
using namespace c4::game;
using c4::physics::Var;
using c4::physics::Vec3;
using c4::physics::v;
namespace fs = std::filesystem;

// Every check runs inside a private XDG_DATA_HOME, never the user's records.
struct Sandbox {
    fs::path root;
    std::string previous;
    bool had_previous{};
    Sandbox() {
        const char* old=std::getenv("XDG_DATA_HOME");
        had_previous=old!=nullptr;
        if (old) previous=old;
        char name[]="/tmp/c4-leaderboard-XXXXXX";
        const char* directory=::mkdtemp(name);
        assert(directory);
        root=directory;
        assert(::setenv("XDG_DATA_HOME",root.c_str(),1)==0);
    }
    ~Sandbox() {
        if (had_previous) assert(::setenv("XDG_DATA_HOME",previous.c_str(),1)==0);
        else assert(::unsetenv("XDG_DATA_HOME")==0);
        std::error_code error;
        fs::remove_all(root,error);
    }
};
std::string bytes(const fs::path& path) {
    std::ifstream file(path,std::ios::binary);
    assert(file);
    return {std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
}
void put(const fs::path& path, std::string_view text) {
    std::ofstream file(path,std::ios::binary|std::ios::trunc);
    file << text;
    assert(file.good());
}
template<class Fn> void board_rejects(Fn fn) {
    bool rejected=false;
    try { fn(); } catch (const LeaderboardError&) { rejected=true; }
    assert(rejected);
}
GhostTrack track(std::string name, double ticks, double x) {
    GhostTrack value;
    value.name=std::move(name);
    value.record_ticks=v(ticks);
    for (std::size_t i=0; i<value.checkpoint_ticks.size(); ++i)
        value.checkpoint_ticks[i]=v(ticks*static_cast<double>(i+1)/10);
    const double middle=ticks/2;
    value.records={{v(0),c4::physics::source(Vec3{x,0,10}),{},0,v(0),0},
                   {v(16),c4::physics::source(Vec3{x+160,32,10}),{},0,v(0),0},
                   {v(middle),c4::physics::source(Vec3{x+900,-400,20}),{},0,v(0),0},
                   {v(ticks),c4::physics::source(Vec3{x+1800,800,30}),{},0,v(0),0}};
    return value;
}

void append_reload_corruption() {
    Sandbox sandbox;
    assert(load_leaderboard().entries.empty());
    const auto first=record_finished_race(track("Driver",200,0),3,1,1700000000);
    record_finished_race(track("Driver",150,0),9,0,1700000100);
    record_finished_race(track("Other",175,0),0,1,1700000200);
    const auto board=load_leaderboard();
    assert(board.entries.size()==3 && first.id==1 && board.entries[2].id==3);
    const auto& entry=board.entries[0];
    assert(entry.time==v(200) && entry.finished_unix==1700000000 && entry.color==3 && entry.ghost_mode==1);
    assert(entry.name=="Driver" && entry.splits[4]==v(100) && entry.ghost=="race-1.rc4");
    assert(best_entry(board)->id==2 && board.entries[2].name=="Other");
    assert(serialize_leaderboard(parse_leaderboard(bytes(leaderboard_path())))==bytes(leaderboard_path()));
    assert(parse_ghost(bytes(ghost_library_directory()/"race-2.rc4")).record_ticks==v(150));

    const auto good=bytes(leaderboard_path());
    auto flipped=good;
    flipped[flipped.find("Other")]='0';
    put(leaderboard_path(),flipped);
    board_rejects([] { load_leaderboard(); });
    // A corrupted board is reported and kept byte-for-byte; nothing about the race is written.
    board_rejects([] { record_finished_race(track("Driver",100,0),0,1,1700000300); });
    assert(bytes(leaderboard_path())==flipped && !fs::exists(ghost_library_directory()/"race-4.rc4"));
    put(leaderboard_path(),good.substr(0,good.size()-1));
    board_rejects([] { load_leaderboard(); });
    put(leaderboard_path(),"C4ROBOT-LEADERBOARD\t2\n");
    board_rejects([] { load_leaderboard(); });
    auto reordered=good;
    reordered.replace(reordered.find("\n2\t")+1,1,"1");
    put(leaderboard_path(),reordered);
    board_rejects([] { load_leaderboard(); });
    put(leaderboard_path(),good);
    assert(load_leaderboard().entries.size()==3);
    // Names follow the native identity rule: original-codec bytes only.
    board_rejects([] { record_finished_race(track("has space",100,0),0,1,1700000400); });
    board_rejects([] { record_finished_race(track("Driver",100,0),10,1,1700000400); });
    assert(bytes(leaderboard_path())==good);
}

void archive_rotation() {
    Sandbox sandbox;
    for (int race=1; race<=25; ++race)
        record_finished_race(track("Driver",race==3 ? 100 : 400+race,0),0,1,1700000000+race);
    const auto board=load_leaderboard();
    assert(board.entries.size()==25 && best_entry(board)->id==3);
    std::size_t files=0;
    for (const auto& item : fs::directory_iterator(ghost_library_directory())) { (void)item; ++files; }
    assert(files==race_ghost_keep+1);
    for (const auto& entry : board.entries) {
        const bool kept=entry.id==3 || entry.id>5;
        assert(entry.ghost.empty()!=kept);
        assert(fs::exists(ghost_library_directory()/("race-"+std::to_string(entry.id)+".rc4"))==kept);
    }
    // A ghost left behind by an interrupted append is removed by the next rotation.
    put(ghost_library_directory()/"race-999.rc4",bytes(ghost_library_directory()/"race-25.rc4"));
    record_finished_race(track("Driver",500,0),0,1,1700000100);
    assert(!fs::exists(ghost_library_directory()/"race-999.rc4"));
    assert(!fs::exists(ghost_library_directory()/"race-6.rc4") && fs::exists(ghost_library_directory()/"race-3.rc4"));
    // Over-capacity recordings are ranked but their ghost is not kept in the library.
    auto full=track("Driver",6000,0);
    full.records.clear();
    for (std::size_t i=0; i<ghost_capacity; ++i)
        full.records.push_back({v(static_cast<double>(i)),{},{},0,v(0),0});
    const auto big=record_finished_race(full,0,0,1700000200);
    assert(big.ghost.empty() && load_leaderboard().entries.back().id==big.id);
}

void import_export_activate() {
    Sandbox sandbox;
    // Original-WDL fixture with authored random padding: imports and exports must keep it verbatim.
    constexpr std::string_view original=
        "ABCD~EFGH~IJKL~$~C~joz&'~kw~p~v~|~(~.~4~:~@~F~L~S~Z~a~gpr~j~p~w~+)~"
        "(~/;~5B~;I~AP~GM~L~R~Y~_e~e~gw$+~`m~ft~l{~rx~w~}~*~06~6~";
    const auto outside=sandbox.root/"outside";
    fs::create_directory(outside);
    put(outside/"original.rc4",original);
    const auto imported=import_ghost(outside/"original.rc4");
    assert(imported.filename()=="import-1.rc4" && bytes(imported)==original);
    assert(import_ghost(outside/"original.rc4")==imported); // No duplicate library copies.
    export_ghost(imported,outside/"exported.rc4");
    assert(bytes(outside/"exported.rc4")==original);
    record_finished_race(track("Driver",300,0),0,1,1700000000);
    const auto race=ghost_library_directory()/"race-1.rc4";
    export_ghost(race,outside/"race.rc4");
    assert(bytes(outside/"race.rc4")==bytes(race));
    fs::remove(race);
    const auto back=import_ghost(outside/"race.rc4");
    assert(back.filename()=="import-2.rc4" && bytes(back)==bytes(outside/"race.rc4"));
    put(outside/"bad.rc4",std::string(original.substr(0,original.size()-1)));
    board_rejects([&] { import_ghost(outside/"bad.rc4"); });
    board_rejects([&] { export_ghost(outside/"bad.rc4",outside/"never.rc4"); });
    assert(!fs::exists(outside/"never.rc4") && !fs::exists(ghost_library_directory()/"import-3.rc4"));

    // Activation backs up the previous ghost and never accepts an invalid replacement.
    save_local_ghost(track("Best",120,0));
    const auto previous=bytes(local_ghost_path());
    activate_ghost(back);
    assert(bytes(local_ghost_path())==bytes(back) && bytes(local_ghost_backup_path())==previous);
    board_rejects([&] { activate_ghost(outside/"bad.rc4"); });
    assert(bytes(local_ghost_path())==bytes(back));
    put(local_ghost_path(),"corrupt");
    activate_ghost(imported);
    assert(bytes(local_ghost_backup_path())=="corrupt" && bytes(local_ghost_path())==original);
    const auto library=list_ghost_library();
    assert(library.ghosts.size()==2 && library.errors.empty() && library.active && library.active->name=="A");
    assert(library.ghosts[0].imported && library.ghosts[0].active==(library.ghosts[0].path==imported));
    put(ghost_library_directory()/"import-9.rc4","junk");
    assert(list_ghost_library().errors.size()==1 && fs::exists(ghost_library_directory()/"import-9.rc4"));
}

struct Race {
    GameContext& context;
    RaceCamera camera;
    FrameTiming time{Var::literal(.5),0,0};
    explicit Race(GameContext& c) : context(c) {
        camera.initialize(context);
        context.state.selected_ghost=Var::literal(1);
        context.state.phase=GamePhase::countdown;
        camera.reset(context);
        for (int frame=0; frame<600 && !context.state.ghost_yaris_start; ++frame) step();
        assert(context.state.ghost_yaris_start.raw==Var::literal(1).raw && context.state.phase==GamePhase::race);
    }
    void step() {
        camera.update_early(context,{},time);
        camera.update_late(context,{},time);
        camera.update_race_start(context,{},time); // countdown/GO run after the vehicle
        ++time.frame_index;
        time.seconds_deadlines+=1.0/32;
    }
    // Drives the camera target through the ten real gates, then waits for the results phase.
    void finish() {
        constexpr std::array<std::array<double,4>,5> gates{{
            {16811.617,52681.492,16126.169,53152.059},{-19825.926,45132.727,-19085.248,45219.867},
            {-43974.715,-30874.541,-45091.395,-31609.875},{-6221.184,-22568.174,-6782.038,-22119.979},
            {27881.670,-32164.383,27565.885,-32102.354}}};
        for (int gate=0; gate<10; ++gate) {
            const auto& g=gates[gate%5];
            const Vec3 a{g[0],g[1],0},b{g[2],g[3],0};
            const double length=std::hypot(b.x-a.x,b.y-a.y);
            const Vec3 normal{-(b.y-a.y)/length,(b.x-a.x)/length,0};
            auto& body=context.physics.body(context.ids.p_camera_target);
            body.angles={};
            body.position=(a+b)*.5;
            // Clear the gate by the original model's published source vertices, as test_race_camera does.
            double low=0,high=0;
            for (std::uint32_t vertex=1; vertex<=4; ++vertex) {
                const auto actual=context.physics.vec_for_vertex(context.ids.p_camera_target,vertex,
                    context.visuals.at(context.ids.p_camera_target).sample);
                const Vec3 offset=actual-body.position;
                const double projection=offset.x*normal.x+offset.y*normal.y;
                if (vertex==1) low=high=projection;
                else { low=std::min(low,projection); high=std::max(high,projection); }
            }
            const Vec3 center=body.position;
            body.position=center+normal*(-low+16);
            step();
            body.position=center+normal*(-high-16);
            step();
        }
        assert(context.state.game_over_ok.raw==Var::literal(1).raw);
        for (int frame=0; frame<400 && context.state.phase!=GamePhase::results; ++frame) step();
        assert(context.state.phase==GamePhase::results);
    }
};

bool same_values(const GhostTrack& a, const GhostTrack& b) {
    if (a.name!=b.name || a.record_ticks!=b.record_ticks || a.checkpoint_ticks!=b.checkpoint_ticks
        || a.records.size()!=b.records.size()) return false;
    for (std::size_t i=0; i<a.records.size(); ++i) {
        const auto& x=a.records[i];
        const auto& y=b.records[i];
        if (x.time!=y.time || x.position.x!=y.position.x || x.position.y!=y.position.y || x.position.z!=y.position.z
            || x.angles.x!=y.angles.x || x.angles.y!=y.angles.y || x.angles.z!=y.angles.z
            || x.action!=y.action || x.frame!=y.frame || x.mode!=y.mode) return false;
    }
    return true;
}

// The web ghost shipped in the user's own C4.wrs (read-only): the WEB003 facts, then a lossless conversion.
void shipped_web_ghost(const fs::path& root) {
    const auto raw=c4::assets::read_resource(root/"C4.wrs::twhlt.rc4");
    const std::string encoded(raw.begin(),raw.end());
    assert(encoded.size()==54943);
    bool local_rejected=false;
    try { parse_ghost(encoded); } catch (const std::invalid_argument&) { local_rejected=true; }
    assert(local_rejected); // Web alphabet and signature, not bhlt.rc4.
    const auto web=parse_web_ghost(encoded);
    const auto& track=web.track;
    assert(track.name=="n.a.n.o" && track.record_ticks.raw==3565104 && track.records.size()==810);
    std::size_t robot=0;
    for (const auto& record : track.records) robot+=static_cast<std::size_t>(record.mode);
    assert(robot==303 && track.records.size()-robot==507);
    assert(web.trailing=="\x20\x0a"); // Kept raw; the original loader stops at the end record.
    const auto& last=track.records.back();
    assert(web.end_record.time==ghost_sentinel && web.end_record.position.x==last.position.x
           && web.end_record.angles.z==last.angles.z && web.end_record.action==last.action);
    assert(web.number_text.front()=="37854" && web.number_text.size()==2+9+811*10);
    // Re-printing values with the engine's str_for_num cycle loses raw units, so it is not used...
    assert(!same_values(parse_ghost(serialize_ghost(track)),track));
    // ...the conversion carries the file's own decimal texts and decodes to identical values.
    const auto local=local_ghost_from_web(web);
    assert(same_values(parse_ghost(local),track));
}

void headless_race(const fs::path& root) {
    Sandbox sandbox;
    const auto outside=sandbox.root/"outside";
    fs::create_directory(outside);
    put(outside/"slow.rc4",serialize_ghost(track("Slow",4000,-3000)));
    put(outside/"chosen.rc4",serialize_ghost(track("Chosen",3000,7000)));
    const auto slow=import_ghost(outside/"slow.rc4");
    const auto chosen_path=import_ghost(outside/"chosen.rc4");
    activate_ghost(slow);
    activate_ghost(chosen_path);
    const auto chosen=parse_ghost(bytes(chosen_path));

    const std::array<std::string_view,1> names{"bogazici.wmb"};
    auto world=c4::assets::load_world(c4::assets::resolve_resources(root/"C4.wrs",names)[0]);
    SharedState state;
    std::vector<VisualState> visuals;
    auto ids=bootstrap_game(world,root,state,visuals);
    c4::physics::PhysicsWorld physics(world);
    c4::audio::Audio audio(48000,c4::audio::Mode::Offline);
    GameRuntime runtime(world,physics,audio,state,ids,visuals,root);
    auto& context=runtime.context();
    {
        Race race(context);
        assert(state.local_ghost_available && state.local_ghost_name=="Chosen" && state.local_ghost_ticks==v(3000));
        assert(state.active_ghost && state.rakip_ismi=="Chosen");
        int matched=0;
        for (int frame=0; frame<96; ++frame) {
            race.step();
            const auto expected=sample_ghost(chosen,state.t_oyun_zaman);
            assert(expected);
            const auto& body=physics.body(ids.p_ghost_arac);
            const auto position=c4::physics::native(expected->record.position);
            assert(body.position.x==position.x && body.position.y==position.y && body.position.z==position.z);
            ++matched;
        }
        assert(matched==96 && state.t_oyun_zaman>v(16)); // Past the first interpolation segment.
        race.finish();
        // Authentic rule: a faster finish replaces the active local ghost; the race is ranked and kept.
        assert(state.record_error.empty());
        const auto board=load_leaderboard();
        assert(board.entries.size()==1 && board.entries[0].time==state.t_oyun_zaman && board.entries[0].ghost_mode==1);
        assert(bytes(local_ghost_path())==bytes(ghost_library_directory()/board.entries[0].ghost));
    }
    // An unreadable bhlt.rc4 is reported and left unchanged even after a faster finish.
    put(local_ghost_path(),"unreadable");
    {
        Race race(context);
        assert(!state.local_ghost_available && !state.record_error.empty() && !state.active_ghost);
        race.finish();
        assert(state.record_error.find("Unreadable bhlt.rc4 left unchanged")!=std::string::npos);
        assert(bytes(local_ghost_path())=="unreadable");
        const auto board=load_leaderboard();
        assert(board.entries.size()==2 && !board.entries[1].ghost.empty());
        // A real race's fractional samples export byte-for-byte.
        export_ghost(ghost_library_directory()/board.entries[1].ghost,outside/"real.rc4");
        assert(bytes(outside/"real.rc4")==bytes(ghost_library_directory()/board.entries[1].ghost));
    }
    // Opt-in: the historical server #1 copy from C4.wrs, raced through the local ghost slot.
    const auto shipped=import_shipped_server_ghost(root);
    assert(shipped.filename()==shipped_server_ghost_file);
    const auto library=list_ghost_library();
    assert(std::any_of(library.ghosts.begin(),library.ghosts.end(),[](const LibraryGhost& g) { return g.shipped && !g.active; }));
    activate_ghost(shipped);
    assert(bytes(local_ghost_backup_path())=="unreadable");
    const auto server=parse_ghost(bytes(shipped));
    {
        Race race(context);
        assert(state.record_error.empty() || state.record_error.find("Unreadable")!=std::string::npos);
        assert(state.local_ghost_available && state.local_ghost_name=="n.a.n.o" && state.local_ghost_ticks.raw==3565104);
        assert(state.active_ghost && state.rakip_ismi=="n.a.n.o");
        bool moved=false;
        const auto start=physics.body(ids.p_ghost_arac).position;
        for (int frame=0; frame<160; ++frame) {
            race.step();
            const auto expected=sample_ghost(server,state.t_oyun_zaman);
            assert(expected);
            const auto& record=expected->record;
            const auto& body=physics.body(record.mode ? ids.p_ghost_robo : ids.p_ghost_arac);
            const auto position=c4::physics::native(record.position);
            assert(body.position.x==position.x && body.position.y==position.y && body.position.z==position.z);
            moved=moved || body.position.x!=start.x;
        }
        assert(moved && state.t_oyun_zaman>server.records[1].time);
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc!=2) { std::cerr<<"usage: test_leaderboard ORIGINAL_ASSET_ROOT\n"; return 2; }
    append_reload_corruption();
    archive_rotation();
    import_export_activate();
    // CI has no original assets: the store checks above still run; the race needs the real world.
    if (!fs::exists(fs::path(argv[1])/"kaynak_kap.rc4")) {
        std::cout<<"local leaderboard, ghost library rotation and import/export checks passed; "
                   "active ghost race skipped (no original assets)\n";
        return 0;
    }
    shipped_web_ghost(argv[1]);
    headless_race(argv[1]);
    std::cout<<"local leaderboard, ghost library rotation, import/export, shipped server ghost and active ghost race checks passed\n";
}
