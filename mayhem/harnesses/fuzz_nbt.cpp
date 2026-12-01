// NBT reader (libnbt++), as the launcher reads servers.dat (ServersPage::parseServersDat) and
// level.dat (World::loadFromLevelDat): read_compound on the raw bytes, then walk the tags the
// launcher reads and re-serialize the result.
#include <cstddef>
#include <cstdint>
#include <sstream>
#include <string>
#include <typeinfo>

#include <io/stream_reader.h>
#include <io/stream_writer.h>
#include <nbt_tags.h>

static void walk(const nbt::tag& t, int depth) {
    if (depth > 64) return;
    switch (t.get_type()) {
        case nbt::tag_type::Compound:
            for (const auto& kv : static_cast<const nbt::tag_compound&>(t))
                walk(kv.second.get(), depth + 1);
            break;
        case nbt::tag_type::List:
            for (const auto& v : static_cast<const nbt::tag_list&>(t)) walk(v.get(), depth + 1);
            break;
        default:
            break;
    }
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    std::string bytes(reinterpret_cast<const char*>(data), size);
    std::istringstream is(bytes);
    try {
        auto pair = nbt::io::read_compound(is);
        nbt::tag_compound& root = *pair.second;
        walk(root, 0);
        // servers.dat layout read by ServersPage
        if (root.has_key("servers", nbt::tag_type::List)) {
            auto& list = root.at("servers").as<nbt::tag_list>();
            for (auto& v : list) {
                auto& s = v.as<nbt::tag_compound>();
                if (s.has_key("name", nbt::tag_type::String)) (void)std::string(s["name"].as<nbt::tag_string>().get());
                if (s.has_key("ip", nbt::tag_type::String)) (void)std::string(s["ip"].as<nbt::tag_string>().get());
                if (s.has_key("acceptTextures", nbt::tag_type::Byte)) (void)s["acceptTextures"].as<nbt::tag_byte>().get();
            }
        }
        // level.dat layout read by World
        if (root.has_key("Data", nbt::tag_type::Compound)) {
            auto& d = root.at("Data").as<nbt::tag_compound>();
            if (d.has_key("LevelName", nbt::tag_type::String)) (void)std::string(d["LevelName"].as<nbt::tag_string>().get());
            if (d.has_key("RandomSeed", nbt::tag_type::Long)) (void)d["RandomSeed"].as<nbt::tag_long>().get();
        }
        std::ostringstream os;
        nbt::io::write_tag(pair.first, root, os);
    } catch (const nbt::io::input_error&) {
    } catch (const std::bad_cast&) {
    } catch (const std::out_of_range&) {
    } catch (const std::invalid_argument&) {
    } catch (const std::length_error&) {
    }
    return 0;
}
