// Publish ImGui triangles in logical coordinates. Unity rasterizes them after
// the game filters. Without the Unity transport, retain native rendering.
extern "C" void ac_menu_viewport(int *w,int *h);
static const char *unity_ui_dir() {
    return std::getenv("AC1_UI_DIR");
}
static void unity_ui_close() {
    if (auto dir=unity_ui_dir()) std::remove((std::string(dir)+"/draw").c_str());
}
struct UnityUiEvent {
    RecompRuntimeUi *ui;
    ~UnityUiEvent() { if (!recomp_runtime_ui_is_open(ui)) unity_ui_close(); }
};
static bool unity_ui_publish(ImGuiIO& io) {
    const char *dir=unity_ui_dir();
    if (!dir) return false;
    const std::string base=std::string(dir)+"/";
    static ImFontAtlas* sent=nullptr;
    if (sent!=io.Fonts) {
        unsigned char *pixels=nullptr;
        int w,h;
        io.Fonts->GetTexDataAsAlpha8(&pixels,&w,&h);
        std::ofstream atlas(base+"atlas",std::ios::binary);
        atlas.write((char*)&w,4).write((char*)&h,4).write((char*)pixels,w*h);
        atlas.close();
        if (!atlas) return false;
        sent=io.Fonts;
    }
    auto *data=ImGui::GetDrawData();
    struct Vertex { ImDrawVert v; ImVec4 clip; };
    static_assert(sizeof(Vertex)==36);
    static std::vector<Vertex> vertices;
    vertices.clear();
    for(int i=0;i<data->CmdListsCount;++i) {
        auto *list=data->CmdLists[i];
        for(const auto& cmd:list->CmdBuffer) {
            if(cmd.UserCallback) continue;
            for(unsigned j=0;j<cmd.ElemCount;++j)
                vertices.push_back({list->VtxBuffer[cmd.VtxOffset+list->IdxBuffer[cmd.IdxOffset+j]],cmd.ClipRect});
        }
    }
    if (vertices.size()>120000) { unity_ui_close(); return false; }
    static unsigned serial=0;
    ++serial;
    std::ofstream frame(base+"next",std::ios::binary);
    frame.write((char*)&serial,4).write((char*)&io.DisplaySize,8)
         .write((char*)vertices.data(),vertices.size()*sizeof(Vertex));
    frame.close();
    if (frame && !std::rename((base+"next").c_str(),(base+"draw").c_str())) return true;
    unity_ui_close();
    return false;
}
