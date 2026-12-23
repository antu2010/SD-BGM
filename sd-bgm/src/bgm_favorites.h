// bgm_favorites.h -- the plugin's own list of favourite songs. It lives only on the SD card (sdbgm_favorites.json next to
// the plugin's other files). Favourites show up under the "most played" songs in the picker.
#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "bgm_picker.h"

namespace bgm {

class Favorites {
public:
    static constexpr size_t kMax = 200;

    explicit Favorites(std::string path = std::string());      // empty path: the plugin's file on the SD card
    static Favorites& instance();

    std::vector<picker::Song> list() const;                    // newest first
    size_t count() const;
    bool contains(const std::string& id) const;
    uint32_t version() const;                                  // changes whenever the list does (the menu refreshes by it)

    // Returns true if the song is a favourite afterwards. Saves to the file at once.
    bool toggle(const picker::Song& s);
    bool add(const picker::Song& s);
    bool remove(const std::string& id);

private:
    void ensureLoaded() const;                                 // caller holds mu_
    bool save() const;
    mutable std::mutex mu_;
    mutable bool loaded_ = false;
    mutable std::vector<picker::Song> items_;                  // oldest first
    std::string path_;
    uint32_t version_ = 1;
};

} // namespace bgm
