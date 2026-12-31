// Publish only accepted changes. The launcher remains the source of defaults.
static void unity_display_change(const RecompRuntimeUiItem *item, int v) {
    const char* token = std::getenv("AC1_RETURN_FILE");
    if (!token) return;
    static int width=-1, aspect=-1, cap=-1, mouse=-1;
    if (is(item, RECOMP_RUNTIME_UI_KEY_WINDOW_SCALE)) width=320*v;
    else if (is(item,"display.aspect")) aspect=v;
    else if (is(item,"display.lock_30fps")) cap=v;
    else if (is(item,"input.mouse_aim_sensitivity")) mouse=v;
    else return;
    const std::string path=std::string(token)+".video", temp=path+".tmp";
    if (auto* f=std::fopen(temp.c_str(),"w")) {
        int written=std::fprintf(f,"width=%d\naspect=%d\ncap=%d\nmouse=%d\n",width,aspect,cap,mouse);
        if (std::fclose(f)==0 && written>0) std::rename(temp.c_str(),path.c_str());
    }
}
