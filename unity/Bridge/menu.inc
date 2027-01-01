// The offscreen SDL window receives the Unity pointer via the bridge.
// Queue edges between render frames, including short clicks.
static struct {
    bool active, held, pressed;
    float x, y, wheel;
    void position(SDL_WindowID id, float px, float py) {
        // Capture logical coordinates at event time. The window can be
        // resized again before the render thread consumes this pointer.
        int w=0,h=0;
        SDL_Window *window=SDL_GetWindowFromID(id);
        if (!window || !SDL_GetWindowSize(window,&w,&h) || w<=0 || h<=0) return;
        x=px/w; y=py/h; active=true;
    }
    void event(const SDL_Event& e) {
        switch (e.type) {
        case SDL_EVENT_MOUSE_MOTION:
            position(e.motion.windowID,e.motion.x,e.motion.y); break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            position(e.button.windowID,e.button.x,e.button.y);
            if (e.button.button==SDL_BUTTON_LEFT) {
                held=e.button.down;
                pressed |= held;
            }
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            position(e.wheel.windowID,e.wheel.mouse_x,e.wheel.mouse_y);
            wheel+=e.wheel.y; break;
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
        if (active) io.AddMousePosEvent(x*io.DisplaySize.x,y*io.DisplaySize.y);
        else io.AddMousePosEvent(-FLT_MAX,-FLT_MAX);
        io.AddMouseButtonEvent(0,held || pressed);
        if (wheel) io.AddMouseWheelEvent(0,wheel);
        wheel=0; pressed=false;
    }
} unity_pointer;
