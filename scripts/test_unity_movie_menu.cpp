// Exercise the real movie transfer policy without creating a window.
#include <cassert>
#include <cstdio>
static bool sio1_link_active, net, runtime, rewindOpen, draw;
static bool psx_netplay_active(){return net;}
static bool psx_runtime_menu_is_open(){return runtime;}
static bool psx_rewind_is_open(){return rewindOpen;}
static bool psx_host_overlay_has_draw(){return draw;}
#if defined(PSX_MENU_HAS_DEFAULT_PROVIDER) && defined(RECOMP_LAUNCHER)
struct Provider {bool is_open;};
static Provider stock, custom;
static Provider *g_ovl;
static bool g_ovl_on, openMenu;
static bool ovl_open(){assert(g_ovl==&stock && stock.is_open);return openMenu;}
static Provider* recomp_ui_psx_menu_provider(){return &stock;}
#endif
#include "../unity/Bridge/movie-menu.inc"

int main(){
    for(int i=0;i<1024;i++){
        sio1_link_active=i&1; net=i&2; runtime=i&4; rewindOpen=i&8; draw=i&16;
        bool closed=false;
#if defined(PSX_MENU_HAS_DEFAULT_PROVIDER) && defined(RECOMP_LAUNCHER)
        g_ovl_on=i&32;
        g_ovl=(i&64)?((i&128)?&stock:&custom):nullptr;
        stock.is_open=i&256;openMenu=i&512;
        closed=(i&992)==480;
#endif
        assert(ac_opening_menu_idle()==((i&15)==0 && (!draw || closed)));
    }
    std::puts("1024 movie menu cases passed");
}
