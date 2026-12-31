// The offscreen SDL window receives the Unity pointer via the bridge.
// Queue edges between render frames, including short clicks.
static struct {
    bool active, held, pressed;
    float x, y, wheel;
    void event(const SDL_Event& e) {
        switch (e.type) {
        case SDL_EVENT_MOUSE_MOTION:
            x=e.motion.x; y=e.motion.y; active=true; break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            x=e.button.x; y=e.button.y; active=true;
            if (e.button.button==SDL_BUTTON_LEFT) {
                held=e.button.down;
                pressed |= held;
            }
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            active=true; wheel+=e.wheel.y; break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            if (std::abs(int(e.gaxis.value))<16000) break;
            [[fallthrough]];
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            *this={}; break;
        }
    }
    void frame(ImGuiIO& io) {
        if (active) io.AddMousePosEvent(x*io.DisplaySize.x/960.f,y*io.DisplaySize.y/540.f);
        else io.AddMousePosEvent(-FLT_MAX,-FLT_MAX);
        io.AddMouseButtonEvent(0,held || pressed);
        if (wheel) io.AddMouseWheelEvent(0,wheel);
        wheel=0; pressed=false;
    }
} unity_pointer;
