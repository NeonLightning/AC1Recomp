/*
 * iso_reader_c.cpp — C wrapper for the C++ ISOReader class
 *
 * Provides iso_open() / iso_read_sector() / iso_close() for use by cdrom.c
 */

#include "host_span_ring.h"
#include "undub.hpp"
#include "mod_runtime.h"
#include <algorithm>
#include <vector>
#include <cstdio>
#include <cstring>

#ifdef AC_CUSTOM_MUSIC
#include "music.hpp"
#include "ac_menu_options.hpp"
#endif
struct Drive final : GameDisc {
    uint64_t overlayMount = 0;
#ifdef AC_CUSTOM_MUSIC
    Music::Player music;
#endif
};
// A state can temporarily mount a second disc. Successful loads close the
// previous drive, rollback closes the new drive. The newest live mount wins.
static std::vector<Drive*> activeDrives;
#ifdef AC_CUSTOM_MUSIC
// Preserve only menu edits across launcher-file refreshes and disc remounts.
static int musicOverrides[AcMenu::Originals - AcMenu::Soundtrack + 1];
template<class Config, class Visit>
static void musicOptions(Config& s, Visit visit) {
    visit(AcMenu::Soundtrack, s.enabled);
    visit(AcMenu::MusicVolume, s.volume);
    visit(AcMenu::Loop, s.loop);
    visit(AcMenu::Seamless, s.seamless);
    visit(AcMenu::Normalize, s.normalize);
    visit(AcMenu::Finish, s.finish);
    visit(AcMenu::Fade, s.fade);
    visit(AcMenu::Live, s.live);
    visit(AcMenu::Shuffle, s.shuffle);
    visit(AcMenu::Originals, s.originals);
}
static void musicApply(Music::Settings& s) {
    musicOptions(s, [](int id, auto& field) {
        int v = musicOverrides[id - AcMenu::Soundtrack];
        if (v) field = v - 1;
    });
}
extern "C" void ac_music_reset_menu() {
    for (auto& v : musicOverrides) v = 0;
}
extern "C" int ac_music_menu_option(int id, int value) {
    const char* config = std::getenv("AC1_MUSIC");
    if (!config || *config < '0' || *config > '2' || config[1] != '|' ||
        activeDrives.empty() || id < AcMenu::Soundtrack || id > AcMenu::Originals) return -1;
    auto& player = activeDrives.back()->music;
    if (value >= 0) {
        musicOverrides[id - AcMenu::Soundtrack] = value + 1;
        if (id == AcMenu::Soundtrack) {
            player = Music::Player{};
            player.init(musicApply);
        } else player.updateOptions();
        return value;
    }
    int result = -1;
    musicOptions(player.options(), [&](int key, const auto& field) {
        if (key == id) result = field;
    });
    return result;
}
#endif

#include "ac_preload_drive.inc"

extern "C" {

#ifdef AC_CUSTOM_MUSIC
int iso_music_menu_enabled(void) {
    return !activeDrives.empty() && activeDrives.back()->music.menuEnabled();
}

int iso_music_menu(int16_t *pcm, unsigned frames) {
    if (activeDrives.empty()) return 0;
    auto &player = activeDrives.back()->music;
    if (pcm) return player.menu(pcm, frames);
    player.leaveMenu();
    return 0;
}

void iso_music_state(const char* path, int save) {
    if (!activeDrives.empty()) activeDrives.back()->music.state(path, save != 0);
}

void iso_music(void* handle, unsigned lba, unsigned ch, int last, int16_t* pcm, unsigned frames) {
    if (handle) static_cast<Drive*>(handle)->music.mix(lba, ch, last != 0, pcm, frames);
}

#endif

int iso_undub_voice(void* handle, uint32_t lba) {
    return handle && static_cast<Drive*>(handle)->voiceSector(lba);
}

void* iso_open(const char* path) {
    auto* reader = new Drive();
    if (!reader->Open(path)) {
        delete reader;
        return nullptr;
    }
#ifdef AC_CUSTOM_MUSIC
    reader->music.init(musicApply);
#endif
    reader->overlayMount = PSXRecompV4::mod_runtime_disc_overlay_mount(
        path, reader->GetBinPath(), reader->liveUndub());
    activeDrives.push_back(reader);
    AcPreload::attach(reader);
    return reader;
}

int iso_read_sector(void* handle, uint32_t lba, uint8_t* buffer, int size) {
    if (!handle || !buffer || size < 2048) return 0;
    auto* reader = static_cast<Drive*>(handle);
    const uint64_t span_t0 = host_span_begin();
    const bool read_ok = mod_runtime_read_disc_extent(lba, 0, buffer, size) ||
        AcPreload::read(reader, lba, false, buffer) || reader->ReadSector(lba, buffer);
    host_span_end(HSPAN_DISC_READ, span_t0, lba);   /* a stalled disk shows here, not as an unexplained frame */
    if (!read_ok) return 0;
    PSXRecompV4::mod_runtime_patch_mounted_disc_sector(reader->overlayMount, lba, 0, buffer, 2048);
    return 1;
}

int iso_read_raw_sector(void* handle, uint32_t lba, uint8_t* buffer, int size) {
    if (!handle || !buffer || size < 2352) return 0;
    auto* reader = static_cast<Drive*>(handle);
    const uint64_t span_t0 = host_span_begin();
    const bool read_ok = mod_runtime_read_disc_extent(lba, 1, buffer, size) ||
        AcPreload::read(reader, lba, true, buffer) || reader->ReadRawSector(lba, buffer);
    host_span_end(HSPAN_DISC_READ, span_t0, lba);
    if (!read_ok) return 0;
    PSXRecompV4::mod_runtime_patch_mounted_disc_sector(reader->overlayMount, lba, 1, buffer, 2352);
    return 1;
}

int iso_read_subq(void* handle, uint32_t lba, uint8_t* buffer, int size,
                  int* valid) {
    if (!handle || !buffer || size < 12 || !valid) return 0;
    const auto* reader=static_cast<Drive*>(handle);
    const uint32_t start=mod_runtime_disc_extent_start();
    if (start && lba>=start && lba<mod_runtime_disc_sector_count(start)) {
        const auto bcd=[](uint32_t v) {return uint8_t((v/10)*16+v%10);};
        std::memset(buffer,0,12);buffer[0]=0x41;
        buffer[1]=bcd(reader->TrackCount()+1);buffer[2]=1;
        const uint32_t rel=lba-start,abs=lba+150;
        buffer[3]=bcd(rel/4500);buffer[4]=bcd(rel/75%60);buffer[5]=bcd(rel%75);
        buffer[6]=bcd(abs/4500);buffer[7]=bcd(abs/75%60);buffer[8]=bcd(abs%75);
        uint16_t crc=0;
        for(unsigned i=0;i<10;++i) {
            crc^=uint16_t(buffer[i])<<8;
            for(unsigned j=0;j<8;++j)crc=uint16_t((crc<<1)^((crc&0x8000)?0x1021:0));
        }
        crc=uint16_t(~crc);buffer[10]=uint8_t(crc);buffer[11]=uint8_t(crc>>8);
        *valid=1;return 1;
    }
    bool crc_valid = false;
    if (!static_cast<Drive*>(handle)->ReadSubChannelQ(
            lba, buffer, &crc_valid)) return 0;
    *valid = crc_valid ? 1 : 0;
    return 1;
}

int iso_has_subq_replacements(void* handle) {
    return handle && static_cast<Drive*>(handle)->HasSubChannelReplacements();
}

uint32_t iso_sector_count(void* handle) {
    if (!handle) return 0;
    auto* reader = static_cast<Drive*>(handle);
    return mod_runtime_disc_sector_count(reader->GetSectorCount());
}

/* CD-track TOC accessors (multi-track / CD-DA support). track is 1-based. */
int iso_track_count(void* handle) {
    if (!handle) return 1;
    return static_cast<Drive*>(handle)->TrackCount() + (mod_runtime_disc_extent_start()?1:0);
}

uint32_t iso_track_start_lba(void* handle, int track) {
    if (!handle) return 0;
    auto* reader=static_cast<Drive*>(handle);
    if (track==reader->TrackCount()+1 && mod_runtime_disc_extent_start()) return mod_runtime_disc_extent_start();
    return reader->TrackStartLBA(track);
}

uint32_t iso_track_pregap_lba(void* handle, int track) {
    auto* reader = static_cast<Drive*>(handle);
    if (reader && track==reader->TrackCount()+1 && mod_runtime_disc_extent_start()) return mod_runtime_disc_extent_start();
    return reader ? reader->TrackPregapLBA(track) : 0;
}

int iso_track_is_audio(void* handle, int track) {
    if (!handle) return 0;
    return static_cast<Drive*>(handle)->TrackIsAudio(track) ? 1 : 0;
}

void iso_close(void* handle) {
    if (!handle) return;
    auto* reader = static_cast<Drive*>(handle);
    activeDrives.erase(std::remove(activeDrives.begin(), activeDrives.end(), reader), activeDrives.end());
    if (AcPreload::mounted == reader)
        AcPreload::attach(activeDrives.empty() ? nullptr : activeDrives.back());
    reader->Close();
    delete reader;
}

/* Audio-only overrides never affect filesystem reads, XA or disc validation. */
int iso_cdda_track_count(void* handle) {
    const int count=mod_runtime_cdda_track_count();
    return count?count:iso_track_count(handle);
}
uint32_t iso_cdda_track_start_lba(void* handle,int track) {
    return mod_runtime_cdda_track_count()?mod_runtime_cdda_track_start(track):iso_track_start_lba(handle,track);
}
uint32_t iso_cdda_track_pregap_lba(void* handle,int track) {
    return mod_runtime_cdda_track_count()?mod_runtime_cdda_track_start(track):iso_track_pregap_lba(handle,track);
}
int iso_cdda_track_is_audio(void* handle,int track) {
    const int count=mod_runtime_cdda_track_count();
    return count?(track>=2 && track<=count):iso_track_is_audio(handle,track);
}
uint32_t iso_cdda_sector_count(void* handle) {
    return mod_runtime_cdda_track_count()?mod_runtime_cdda_track_start(0):iso_sector_count(handle);
}
int iso_read_cdda_sector(void* handle,uint32_t lba,uint8_t* buffer,int size) {
    if(!handle || !buffer || size<2352) return 0;
    if(!mod_runtime_cdda_track_count()) return iso_read_raw_sector(handle,lba,buffer,size);
    uint32_t source=0;
    const int kind=mod_runtime_read_cdda_sector(lba,buffer,size,&source);
    return kind==1 || (kind==2 && static_cast<Drive*>(handle)->ReadRawSector(source,buffer));
}

} /* extern "C" */
