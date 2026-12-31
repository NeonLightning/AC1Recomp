"""Compile the film window and its controller with synthetic drive and state changes."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

def check(root, drive, movie):
    head = r"""
#include "ac_preload_reader.hpp"
#include "ac_preload_pp.hpp"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <mutex>
namespace AcPreload {
"""
    common = drive[drive.index('struct FilmWindows {'):]
    common = common[:common.index('\n#endif')]
    stubs = r"""
}
using namespace AcPreload;
#define AC1_FMV_WINDOW 1
static bool enabled=true, io=true, active=true, ui=false, paused=false;
static bool depth24=true, mdec=true, check=false, replay=false, deny=false;
static unsigned enters=0,exits=0,ac_preload_revision=10;
#define ac_io io
static bool pgxp_active() { return active; }
extern "C" int ac_opening_precision(int movie) {
    bool next = !movie || deny;
    if (next!=active) { if (next) ++exits; else ++enters; }
    active=next; return !active;
}
static bool gpu_display_is_depth24(){return depth24;}
static bool mdec_recently_active(int){return mdec;}
static bool psx_selfcheck_input_locked(){return check;}
static bool psx_start_consumer_enabled(){return replay;}
static bool psx_host_ui_capture_active(){return ui;}
static bool psx_host_pause_depth(){return paused;}
static bool ac_opening_menu_idle(){return enabled;}
static bool s_present_shot_pending=false;
static std::mutex s_present_shot_mtx;
"""
    tests=r"""
static unsigned checks;
static void tick(unsigned lba,bool quiet=true) {
    movieCursor.store(filmWindows.cursor(lba),std::memory_order_relaxed);
    ac_opening.tick(quiet);
}
static void expect_left() {
    assert(!ac_opening.stream && !ac_opening.last && !ac_opening.frames);
    assert(active && !ac_opening.blocked && !ac_unity_film_direct());
}
static void exercise(unsigned start, unsigned end, bool opening) {
    unsigned before=enters,prev=exits;
    tick(start); assert(active);
    assert((ac_opening_cursor()==start)==opening);
    for (unsigned lba=start+1;lba<start+32;++lba) {
        tick(lba);
        assert(!active && ac_opening.frames==lba-start);
        assert(bool(ac_unity_film_direct())==opening);
        assert((ac_opening.stream==0)==opening);
        assert(!ac_opening.blocked);
    }
    assert(enters==before+1);
    tick(end);expect_left();
    assert(exits==prev+1);
    tick(start);tick(start+1);assert(!active);
    tick(start);expect_left();
    tick(start);tick(start+1);tick(start+26);expect_left();
    tick(start);tick(start+1);
    for(unsigned i=0;i<8;++i) tick(start+1);
    assert(!active);
    tick(start+1);expect_left();
    for(bool *p : {&ui,&paused,&check,&replay,&io,&depth24,&mdec}){
        tick(start);tick(start+1);assert(!active);
        *p=!*p;tick(start+2);expect_left();*p=!*p;
    }
    tick(start);tick(start+1);tick(start+2,false);expect_left();
    tick(start);tick(start+1);ac_opening_reset();expect_left();
    tick(start);deny=true;tick(start+1);deny=false;
    tick(start+2);assert(ac_opening.blocked && active);
    tick(0);expect_left();
    tick(start);tick(start+1);assert(!active);active=true;
    tick(start+2);assert(active && ac_opening.blocked);
    tick(0);expect_left();
    tick(end-2);tick(end-1);assert(!active);
    tick(end);expect_left();
}
static void sweep(const DriveLayout& d, unsigned size, const Plan::Extent *films, unsigned n) {
    filmWindows.configure(d,size);
    const auto intro=d.combat?d.combat->opening:d.film;
    assert(filmWindows.count==n-2);
    for(unsigned s=0;s<=size;++s){
        unsigned which=0;
        for(unsigned j=0;j<n;++j) if(s>=films[j].start && s-films[j].start<films[j].length) which=j+1;
        auto key=filmWindows.cursor(s);
        assert(bool(key)==bool(which));
        assert((key&FilmWindows::mask)==(which?s:0u));
        assert(bool(key>>24)==(which && !(s>=intro.first && s<intro.end)));
        ++checks;
    }
    for(unsigned i=0;i<n;++i) {
        auto f=films[i];
        if(f.start==intro.second)continue;
        bool opening=f.start==intro.first;
        exercise(f.start,opening?intro.end:f.start+f.length,opening);
    }
}
int main() {
    for(unsigned shift:{0u,855u}){
        DriveLayout d;
        d.shift=shift;
        for(auto& f:d.movies) f.start+=shift;
        d.film.first+=shift;d.film.second+=shift;d.film.end+=shift;
        for(auto rev:{10u,11u}){
            ac_preload_revision=rev;
            sweep(d,shift?223818:223112,d.movies,std::size(d.movies));
        }
        d.movies[1].start=d.movies[0].start;
        filmWindows.configure(d,223112);assert(filmWindows.count==0);
        filmWindows.configure(d,0);assert(filmWindows.count==0);
    }
    using namespace Combat::Project;
    for(const auto* disc:{&Stock::disc,&Undub::disc}){
        DriveLayout d;
        d.combat=disc;d.setProjectAudio();
        ac_preload_revision=Combat::pp;
        const auto* first=disc->spans+disc->streams.start+20;
        sweep(d,disc->sectors,first,5);
        filmWindows.configure(d,disc->sectors-1);
        assert(!filmWindows.count);
        d.projectAudio=false;
        filmWindows.configure(d,disc->sectors);
        assert(!filmWindows.count);
        auto other=*disc;other.revision=13;
        d.combat=&other;
        filmWindows.configure(d,disc->sectors);
        assert(!filmWindows.count && !filmWindows.opening.first);
    }
    std::printf("PASS %u sector boundaries and guarded film entry/exit tests\n",checks);
}
"""
    with tempfile.TemporaryDirectory() as wd:
        code=Path(wd)/'windows.cpp'
        code.write_text(head+common+stubs+movie+'\n'+tests)
        dst=code.with_suffix('')
        subprocess.run([os.environ.get('CXX','c++'),'-std=c++17','-Wall','-Wextra','-O2','-pthread','-I',str(root/'psxrecomp/runtime/src'),str(code),'-o',str(dst)],check=True)
        subprocess.run([str(dst)],check=True,env=dict(os.environ,AC1_MOVIE_HANDOFF='1',AC1_FMV_WINDOW='1'))

if __name__=='__main__':
    check(ROOT,(ROOT/'psxrecomp/runtime/src/ac_preload_drive.inc').read_text(),
          (ROOT/'unity/Bridge/movie.inc').read_text())
