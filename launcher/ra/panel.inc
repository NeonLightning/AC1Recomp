// Main launcher only. Game processes never prompt for credentials.
namespace AchievementPanel {
using namespace Achievements;
static Account saved = account();
static char username[96]{}, password[256]{};
static bool connecting = false;
static std::string message;

static void logged_in(int result, const char*, rc_client_t* client, void*) {
    connecting = false;
    if (result != RC_OK) {
        message = "Sign-in failed. Check your username, password and network connection.";
        return;
    }
    const auto* user = rc_client_get_user_info(client);
    if (!user || !user->token || !*user->token || !remember(*user)) {
        message = "Could not save the login token. Check your account storage.";
        return;
    }
    saved = account();
    message = saved.token.empty() ? "Could not read the saved token." : "";
}

static void draw() {
    ImGui::TextUnformatted("RetroAchievements");
    ImGui::Separator();
    ImGui::Spacing();
    ImGui::TextWrapped("Casual mode  /  All three games");
    ImGui::TextWrapped("Powered by RetroAchievements (retroachievements.org)");
    ImGui::TextWrapped("AC1Recomp connects directly to RetroAchievements. RecompLauncher never receives your account or progress.");
    ImGui::Spacing();
    if (!saved.token.empty()) {
        ImGui::Text("Signed in as %s", saved.username.c_str());
        ImGui::TextWrapped("Achievements start automatically when you play. Cheats or Target Assist disable achievements.");
        ImGui::Spacing();
        if (ImGui::Button("Sign out")) {
            if (forget()) {
                saved = {};
                shutdown();
                message.clear();
            } else message = "Could not remove the saved token.";
        }
    } else {
        ImGui::TextWrapped("Sign in once here to unlock achievements. Leave this blank to play offline.");
        ImGui::Spacing();
        ImGui::BeginDisabled(connecting);
        ImGui::TextUnformatted("Username");
        ImGui::InputText("##ra_username", username, sizeof(username));
        ImGui::TextUnformatted("Password");
        bool enter = ImGui::InputText("##ra_password", password, sizeof(password),
                ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::Spacing();
        ImGui::BeginDisabled(!*username || !*password);
        bool submit = ImGui::Button(connecting ? "Signing in..." : "Sign in");
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        if (!connecting && *username && *password && (submit || enter)) {
            message.clear();
            if (auto* c = create(nullptr)) {
                connecting = true;
                rc_client_begin_login_with_password(c, username, password, logged_in, nullptr);
            } else message = "Could not start RetroAchievements.";
            SDL_memset(password, 0, sizeof(password));
        }
        ImGui::Spacing();
        ImGui::TextWrapped("This device saves your username and a login token. Your password is never saved.");
        if (ImGui::Button("RetroAchievements website")) SDL_OpenURL("https://retroachievements.org/");
    }
    if (!message.empty()) ImGui::TextWrapped("%s", message.c_str());
}
}
