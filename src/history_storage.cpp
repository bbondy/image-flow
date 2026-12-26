#include "history_storage.h"
#include <algorithm>
#include <array>
#include <fstream>
#include <nlohmann/json.hpp>
#include <zlib.h>

namespace fs = std::filesystem;
using Json = nlohmann::json;
namespace {
constexpr int checkpointInterval = 10;
using Block = std::array<unsigned char, 65536>;

class Delta {
    gzFile file;

  public:
    Delta(const fs::path &path, const char *mode) : file(gzopen(path.c_str(), mode)) {
        if (!file) throw std::runtime_error("Cannot open history delta");
    }
    ~Delta() {
        if (file) gzclose(file);
    }
    Delta(const Delta &) = delete;
    Delta &operator=(const Delta &) = delete;
    void write(const Block &bytes, int n) {
        if (gzwrite(file, bytes.data(), n) != n) throw std::runtime_error("Cannot write history delta");
    }
    void read(Block &bytes, int n) {
        if (gzread(file, bytes.data(), n) != n) throw std::runtime_error("Invalid history delta");
    }
    void finish(bool reading) {
        if (reading && (gzgetc(file) != -1 || !gzeof(file)))
            throw std::runtime_error("Trailing history data");
        int result = gzclose(file);
        file = nullptr;
        if (result != Z_OK) throw std::runtime_error("Corrupt history delta");
    }
};
} // namespace

// XOR against a zero-extended parent. Sparse pixel edits become long zero runs,
// including on noisy layers. Retain the exact serialized length for truncations.
void storeRevision(const fs::path &dir, const fs::path &parent, Json &log) {
    const int id = log.at("head");
    auto &revs = log["revisions"];
    auto &revision = revs.at(id);
    int depth = revs.at(revision.at("parent").get<int>()).value("depth", 0) + 1;
    auto input = dir / "edit.tmp";
    if (depth >= checkpointInterval) {
        revision["storage"] = "checkpoint";
        fs::copy_file(input, dir / "checkpoint.tmp", fs::copy_options::overwrite_existing);
        fs::rename(dir / "checkpoint.tmp", dir / (std::to_string(id) + ".iflow"));
        return;
    }
    std::ifstream base(parent, std::ios::binary), updated(input, std::ios::binary);
    if (!base || !updated) throw std::runtime_error("Cannot read revision");
    Delta delta(dir / "delta.tmp", "wb1");
    Block bytes, prior;
    uLong crc = 0;
    while (updated.peek() != EOF) {
        updated.read(reinterpret_cast<char *>(bytes.data()), bytes.size());
        int n = updated.gcount();
        crc = crc32(crc, bytes.data(), n);
        base.read(reinterpret_cast<char *>(prior.data()), n);
        for (int i = 0; i < base.gcount(); ++i)
            bytes[i] ^= prior[i];
        delta.write(bytes, n);
    }
    if (base.bad() || updated.bad()) throw std::runtime_error("Cannot read revision");
    delta.finish(false);
    fs::rename(dir / "delta.tmp", dir / (std::to_string(id) + ".delta"));
    revision["storage"] = "delta";
    revision["depth"] = depth;
    revision["size"] = fs::file_size(input);
    revision["crc32"] = crc;
}

// Stream the whole chain in one pass, using bounded memory even on large projects.
// Revisions without a storage tag are full snapshots from older releases.
fs::path restoreRevision(const fs::path &dir, const Json &log, int revision) {
    auto &revs = log.at("revisions");
    if (revision < 0 || size_t(revision) >= revs.size()) throw std::runtime_error("Unknown revision");
    struct Step {
        Delta delta;
        uintmax_t size;
        uLong expected, crc = 0;
        Step(const fs::path &path, const Json &rev)
            : delta(path, "rb"), size(rev.at("size")), expected(rev.at("crc32")) {}
    };
    std::vector<std::unique_ptr<Step>> chain;
    while (true) {
        auto storage = revs.at(revision).value("storage", "checkpoint");
        if (storage == "unchanged") {
            int parent = revs.at(revision).at("parent");
            if (parent < 0 || parent >= revision) throw std::runtime_error("Invalid unchanged revision");
            revision = parent;
            continue;
        }
        if (storage != "delta") break;
        auto &rev = revs.at(revision);
        int parent = rev.at("parent");
        if (parent < 0 || parent >= revision || chain.size() >= checkpointInterval)
            throw std::runtime_error("Invalid history chain");
        chain.push_back(std::make_unique<Step>(dir / (std::to_string(revision) + ".delta"), rev));
        revision = parent;
    }
    auto checkpoint = dir / (std::to_string(revision) + ".iflow");
    if (chain.empty()) return checkpoint;
    std::reverse(chain.begin(), chain.end());
    uintmax_t largest = 0;
    for (auto &step : chain)
        largest = std::max(largest, step->size);
    std::ifstream in(checkpoint, std::ios::binary);
    if (!in) throw std::runtime_error("Missing checkpoint");
    auto path = dir / "restore.tmp";
    std::ofstream out(path, std::ios::binary);
    out.exceptions(std::ios::failbit | std::ios::badbit);
    Block bytes, patch;
    for (uintmax_t offset = 0; offset < largest; offset += bytes.size()) {
        in.read(reinterpret_cast<char *>(bytes.data()), bytes.size());
        if (in.bad()) throw std::runtime_error("Cannot read checkpoint");
        int valid = in.gcount();
        for (auto &step : chain) {
            int n = offset >= step->size ? 0 : std::min<uintmax_t>(bytes.size(), step->size - offset);
            if (n > 0) {
                step->delta.read(patch, n);
                for (int i = 0; i < n; ++i)
                    bytes[i] = i < valid ? bytes[i] ^ patch[i] : patch[i];
                step->crc = crc32(step->crc, bytes.data(), n);
            }
            valid = n;
        }
        out.write(reinterpret_cast<char *>(bytes.data()), valid);
    }
    out.close();
    for (auto &step : chain) {
        step->delta.finish(true);
        if (step->crc != step->expected) throw std::runtime_error("History checksum mismatch");
    }
    return path;
}
