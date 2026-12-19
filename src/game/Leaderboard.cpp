#include "Leaderboard.hpp"
#include "assets/Resources.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <system_error>
#include <unordered_set>

namespace c4::game {
using physics::Var;
namespace {
constexpr std::string_view header="C4ROBOT-LEADERBOARD\t1";
constexpr std::size_t max_leaderboard_bytes=8*1024*1024;
constexpr std::size_t max_name=128;
constexpr std::string_view race_prefix="race-";
constexpr std::string_view import_prefix="import-";
constexpr std::string_view ghost_suffix=".rc4";

[[noreturn]] void corrupt(std::size_t line, const char* reason) {
    throw LeaderboardError("Leaderboard line "+std::to_string(line)+": "+reason);
}
std::uint32_t fnv1a(std::string_view text) {
    std::uint32_t hash=2166136261u;
    for (const unsigned char byte : text) { hash^=byte; hash*=16777619u; }
    return hash;
}
template<class T> bool parse_integer(std::string_view text, T& value) {
    if (text.empty() || (text.size()>1 && text[0]=='0') || text=="-0") return false;
    if (text.size()>1 && text[0]=='-' && text[1]=='0') return false;
    const auto result=std::from_chars(text.data(),text.data()+text.size(),value);
    return result.ec==std::errc{} && result.ptr==text.data()+text.size();
}
bool valid_name(std::string_view name) {
    if (name.empty() || name.size()>max_name) return false;
    return std::all_of(name.begin(),name.end(),[](unsigned char c) { return c>=36 && c<=125; });
}
std::string race_ghost_name(std::uint64_t id) {
    return std::string(race_prefix)+std::to_string(id)+std::string(ghost_suffix);
}
// Number in prefix<N>.rc4, or nullopt.
std::optional<std::uint64_t> numbered(std::string_view name, std::string_view prefix) {
    if (!name.starts_with(prefix) || !name.ends_with(ghost_suffix)) return std::nullopt;
    const auto digits=name.substr(prefix.size(),name.size()-prefix.size()-ghost_suffix.size());
    std::uint64_t value{};
    if (!parse_integer(digits,value) || value==0) return std::nullopt;
    return value;
}
void validate_entry(const LeaderboardEntry& entry, std::size_t line) {
    if (entry.id==0) corrupt(line,"invalid race id");
    if (entry.finished_unix<0) corrupt(line,"invalid finish date");
    if (entry.time.raw<=0) corrupt(line,"invalid race time");
    Var previous{};
    for (const Var split : entry.splits) {
        if (split.raw<0 || split.raw>entry.time.raw || split.raw<previous.raw) corrupt(line,"invalid checkpoint splits");
        previous=split;
    }
    if (!valid_name(entry.name)) corrupt(line,"player name is not original-codec representable");
    if (entry.color<0 || entry.color>9) corrupt(line,"invalid car colour");
    if (entry.ghost_mode<0 || entry.ghost_mode>2) corrupt(line,"invalid ghost mode");
    if (!entry.ghost.empty() && entry.ghost!=race_ghost_name(entry.id)) corrupt(line,"invalid ghost file name");
}
std::vector<std::string_view> split(std::string_view text, char separator) {
    std::vector<std::string_view> fields;
    std::size_t start=0;
    for (;;) {
        const auto end=text.find(separator,start);
        fields.push_back(text.substr(start,end==std::string_view::npos ? std::string_view::npos : end-start));
        if (end==std::string_view::npos) return fields;
        start=end+1;
    }
}
template<class Fn> auto store_errors(const std::filesystem::path& path, Fn fn) {
    try {
        return fn();
    } catch (const LeaderboardError&) {
        throw;
    } catch (const GhostSaveError& error) {
        throw LeaderboardError(path.string()+": "+error.what());
    } catch (const std::exception& error) {
        throw LeaderboardError(path.string()+": "+error.what());
    }
}
// Lower time wins; earlier race wins ties.
bool better(const LeaderboardEntry& a, const LeaderboardEntry& b) {
    return a.time.raw<b.time.raw || (a.time.raw==b.time.raw && a.id<b.id);
}
std::filesystem::path real_parent(const std::filesystem::path& destination) {
    const auto parent=destination.has_parent_path() ? destination.parent_path() : std::filesystem::current_path();
    return std::filesystem::canonical(parent)/destination.filename();
}
} // namespace

std::filesystem::path leaderboard_path() { return local_data_directory()/"leaderboard.txt"; }
std::filesystem::path ghost_library_directory() { return local_data_directory()/"ghosts"; }
std::filesystem::path local_ghost_backup_path() { return local_data_directory()/"bhlt.rc4.bak"; }

std::string serialize_leaderboard(const Leaderboard& board) {
    std::string output(header);
    output.push_back('\n');
    std::uint64_t previous=0;
    std::size_t line=1;
    for (const auto& entry : board.entries) {
        validate_entry(entry,++line);
        if (entry.id<=previous) corrupt(line,"race ids are not increasing");
        previous=entry.id;
        std::string row=std::to_string(entry.id)+'\t'+std::to_string(entry.finished_unix)+'\t'
            +std::to_string(entry.time.raw)+'\t';
        for (std::size_t i=0; i<entry.splits.size(); ++i) {
            if (i) row.push_back(',');
            row+=std::to_string(entry.splits[i].raw);
        }
        row+='\t'+std::to_string(entry.color)+'\t'+std::to_string(entry.ghost_mode)+'\t'
            +(entry.ghost.empty() ? std::string("-") : entry.ghost)+'\t'+entry.name;
        char checksum[9];
        std::snprintf(checksum,sizeof checksum,"%08x",fnv1a(row));
        output+=row;
        output.push_back('\t');
        output+=checksum;
        output.push_back('\n');
    }
    return output;
}

Leaderboard parse_leaderboard(std::string_view text) {
    if (text.size()>max_leaderboard_bytes) throw LeaderboardError("Leaderboard file is too large");
    if (text.empty() || text.back()!='\n') throw LeaderboardError("Leaderboard file is truncated");
    auto lines=split(text.substr(0,text.size()-1),'\n');
    if (lines.front()!=header) {
        if (lines.front().starts_with("C4ROBOT-LEADERBOARD\t"))
            throw LeaderboardError("Unsupported leaderboard version");
        throw LeaderboardError("Not a C4 Robot leaderboard file");
    }
    Leaderboard board;
    board.entries.reserve(lines.size()-1);
    std::uint64_t previous=0;
    for (std::size_t index=1; index<lines.size(); ++index) {
        const auto number=index+1;
        const auto fields=split(lines[index],'\t');
        if (fields.size()!=9) corrupt(number,"wrong field count");
        const auto content=lines[index].substr(0,lines[index].size()-fields[8].size()-1);
        std::uint32_t stored{};
        const auto result=std::from_chars(fields[8].data(),fields[8].data()+fields[8].size(),stored,16);
        if (fields[8].size()!=8 || result.ec!=std::errc{} || result.ptr!=fields[8].data()+8
            || stored!=fnv1a(content)) corrupt(number,"checksum mismatch");
        LeaderboardEntry entry;
        if (!parse_integer(fields[0],entry.id)) corrupt(number,"invalid race id");
        if (!parse_integer(fields[1],entry.finished_unix)) corrupt(number,"invalid finish date");
        if (!parse_integer(fields[2],entry.time.raw)) corrupt(number,"invalid race time");
        const auto splits=split(fields[3],',');
        if (splits.size()!=entry.splits.size()) corrupt(number,"wrong checkpoint count");
        for (std::size_t i=0; i<splits.size(); ++i)
            if (!parse_integer(splits[i],entry.splits[i].raw)) corrupt(number,"invalid checkpoint split");
        if (!parse_integer(fields[4],entry.color)) corrupt(number,"invalid car colour");
        if (!parse_integer(fields[5],entry.ghost_mode)) corrupt(number,"invalid ghost mode");
        if (fields[6]!="-") entry.ghost=fields[6];
        entry.name=fields[7];
        validate_entry(entry,number);
        if (entry.id<=previous) corrupt(number,"race ids are not increasing");
        previous=entry.id;
        board.entries.push_back(std::move(entry));
    }
    return board;
}

Leaderboard load_leaderboard() {
    const auto path=leaderboard_path();
    return store_errors(path,[&] {
        const auto text=read_local_file(path,max_leaderboard_bytes);
        return text ? parse_leaderboard(*text) : Leaderboard{};
    });
}

const LeaderboardEntry* best_entry(const Leaderboard& board) {
    const LeaderboardEntry* best=nullptr;
    for (const auto& entry : board.entries)
        if (!best || better(entry,*best)) best=&entry;
    return best;
}

LeaderboardEntry record_finished_race(const GhostTrack& track, int color, int ghost_mode,
                                      std::int64_t finished_unix) {
    auto board=load_leaderboard(); // A corrupted board throws before anything is written.
    LeaderboardEntry entry;
    entry.id=board.entries.empty() ? 1 : board.entries.back().id+1;
    entry.finished_unix=finished_unix;
    entry.time=track.record_ticks;
    entry.splits=track.checkpoint_ticks;
    entry.name=track.name;
    entry.color=color;
    entry.ghost_mode=ghost_mode;
    validate_entry(entry,board.entries.size()+2);
    const auto directory=ghost_library_directory();
    // Only ghosts the original loader accepts are kept; the over-capacity archive stays separate.
    if (track.records.size()<=ghost_import_capacity) {
        std::string encoded;
        try { encoded=serialize_ghost(track); }
        catch (const std::invalid_argument& error) { throw LeaderboardError(std::string("Race ghost not kept: ")+error.what()); }
        entry.ghost=race_ghost_name(entry.id);
        store_errors(directory,[&] { write_local_file_atomic(directory/entry.ghost,encoded); });
    }
    board.entries.push_back(entry);
    if (board.entries.size()>leaderboard_capacity) {
        const auto best_id=best_entry(board)->id;
        const auto oldest=std::find_if(board.entries.begin(),board.entries.end(),
            [&](const LeaderboardEntry& value) { return value.id!=best_id; });
        board.entries.erase(oldest);
    }
    const auto best_id=best_entry(board)->id;
    const auto newest=board.entries.size()>race_ghost_keep ? board.entries.size()-race_ghost_keep : 0;
    std::unordered_set<std::string> kept;
    for (std::size_t i=0; i<board.entries.size(); ++i) {
        auto& value=board.entries[i];
        if (i<newest && value.id!=best_id) value.ghost.clear();
        if (!value.ghost.empty()) kept.insert(value.ghost);
    }
    const auto path=leaderboard_path();
    store_errors(path,[&] { write_local_file_atomic(path,serialize_leaderboard(board)); });
    // Remove race ghosts no entry references (rotated out, or left by an interrupted append).
    std::error_code error;
    for (std::filesystem::directory_iterator it(directory,error), end; !error && it!=end; it.increment(error)) {
        const auto name=it->path().filename().string();
        if (numbered(name,race_prefix) && !kept.contains(name)) {
            std::error_code ignored;
            std::filesystem::remove(it->path(),ignored); // A leftover is retried on the next race.
        }
    }
    return board.entries.back();
}

GhostLibrary list_ghost_library() {
    GhostLibrary library;
    auto& board=library.board;
    try { board=load_leaderboard(); }
    catch (const LeaderboardError& error) { library.errors.emplace_back(error.what()); }
    std::optional<std::string> active_bytes;
    try {
        const auto path=local_ghost_path();
        active_bytes=read_local_file(path,ghost_max_bytes);
        if (active_bytes) {
            try { library.active=parse_ghost(*active_bytes); }
            catch (const std::exception& error) { library.errors.push_back(path.string()+": "+error.what()); }
        }
    } catch (const std::exception& error) { library.errors.emplace_back(error.what()); }
    std::filesystem::path directory;
    try { directory=ghost_library_directory(); }
    catch (const std::exception&) { return library; }
    std::error_code error;
    for (std::filesystem::directory_iterator it(directory,error), end; !error && it!=end; it.increment(error)) {
        const auto name=it->path().filename().string();
        const bool race=numbered(name,race_prefix).has_value();
        const bool imported=numbered(name,import_prefix).has_value();
        const bool shipped=name==shipped_server_ghost_file;
        if (!race && !imported && !shipped) continue;
        try {
            const auto bytes=read_local_file(it->path(),ghost_max_bytes);
            if (!bytes) continue;
            const auto track=parse_ghost(*bytes);
            LibraryGhost ghost{it->path(),imported,shipped,active_bytes && *active_bytes==*bytes,track.name,
                               track.record_ticks,track.records.size(),std::nullopt};
            for (const auto& entry : board.entries)
                if (entry.ghost==name) ghost.entry=entry;
            library.ghosts.push_back(std::move(ghost));
        } catch (const std::exception& failure) {
            library.errors.push_back(it->path().string()+": "+failure.what());
        }
    }
    if (error && error!=std::errc::no_such_file_or_directory)
        library.errors.push_back(directory.string()+": "+error.message());
    std::sort(library.ghosts.begin(),library.ghosts.end(),[](const LibraryGhost& a, const LibraryGhost& b) {
        if (a.shipped!=b.shipped) return !a.shipped;
        if (a.imported!=b.imported) return !a.imported;
        if (a.record_ticks.raw!=b.record_ticks.raw) return a.record_ticks.raw<b.record_ticks.raw;
        return a.path.filename()<b.path.filename();
    });
    return library;
}

std::string validated_ghost_bytes(const std::filesystem::path& path) {
    return store_errors(path,[&] {
        auto bytes=read_local_file(path,ghost_max_bytes);
        if (!bytes) throw LeaderboardError(path.string()+": ghost file does not exist");
        // Bytes are only ever copied, never re-encoded: the engine's str_for_num cycle is lossy.
        parse_ghost(*bytes);
        return std::move(*bytes);
    });
}

std::filesystem::path import_ghost(const std::filesystem::path& file) {
    const auto source=store_errors(file,[&] { return std::filesystem::canonical(file); });
    const auto bytes=validated_ghost_bytes(source);
    const auto directory=ghost_library_directory();
    std::uint64_t next=1;
    std::size_t imports=0;
    std::error_code error;
    for (std::filesystem::directory_iterator it(directory,error), end; !error && it!=end; it.increment(error)) {
        const auto name=it->path().filename().string();
        const auto race=numbered(name,race_prefix);
        const auto number=numbered(name,import_prefix);
        if (!race && !number && name!=shipped_server_ghost_file) continue;
        // The same ghost already in the library is reused rather than duplicated.
        try { if (read_local_file(it->path(),ghost_max_bytes)==bytes) return it->path(); }
        catch (const std::exception&) {}
        if (number) { ++imports; next=std::max(next,*number+1); }
    }
    if (imports>=imported_ghost_capacity)
        throw LeaderboardError("Ghost library already holds "+std::to_string(imported_ghost_capacity)+" imported ghosts");
    const auto target=directory/(std::string(import_prefix)+std::to_string(next)+std::string(ghost_suffix));
    store_errors(target,[&] { write_local_file_atomic(target,bytes); });
    return target;
}

std::filesystem::path import_shipped_server_ghost(const std::filesystem::path& asset_root) {
    const auto member=asset_root/"C4.wrs::twhlt.rc4";
    const auto local=store_errors(member,[&] {
        const auto raw=c4::assets::read_resource(member);
        return local_ghost_from_web(parse_web_ghost(std::string_view(reinterpret_cast<const char*>(raw.data()),raw.size())));
    });
    const auto target=ghost_library_directory()/std::string(shipped_server_ghost_file);
    store_errors(target,[&] { write_local_file_atomic(target,local); });
    return target;
}

void export_ghost(const std::filesystem::path& source, const std::filesystem::path& destination) {
    const auto bytes=validated_ghost_bytes(source);
    store_errors(destination,[&] {
        const auto target=real_parent(destination);
        write_local_file_atomic(target,bytes);
        // Round trip: the written file must read back byte-identical and decode again.
        if (read_local_file(target,ghost_max_bytes)!=bytes) throw LeaderboardError("exported ghost did not read back identically");
        parse_ghost(bytes);
    });
}

void activate_ghost(const std::filesystem::path& source) {
    const auto bytes=validated_ghost_bytes(source);
    const auto active=local_ghost_path();
    store_errors(active,[&] {
        // The previous ghost is kept byte-for-byte, even when it is unreadable as a ghost.
        const auto current=read_local_file(active,ghost_max_bytes);
        if (current==bytes) return;
        if (current) write_local_file_atomic(local_ghost_backup_path(),*current);
        write_local_file_atomic(active,bytes);
    });
}
} // namespace c4::game
