// Use the existing casual-mode client's live state. No account details go into logs.
namespace Achievements {
static const char *unity_reason="Offline. Sign in from the Achievements tab.";
static void unity_status() {
    std::string text="RetroAchievements   |   ";
    if (!game) text+=unity_reason;
    else switch (rl_ra_status()) {
    case RL_RA_ACTIVE: {
        rc_client_user_game_summary_t s{};
        rc_client_get_user_game_summary(game,&s);
        text+="Casual   "+std::to_string(s.num_unlocked_achievements)+" / "+
          std::to_string(s.num_promoted_achievements)+" unlocked   "+
          std::to_string(s.points_unlocked)+" points";
        break;
    }
    case RL_RA_SIGNING_IN: text+="Signing in..."; break;
    case RL_RA_SIGNED_IN:
    case RL_RA_LOADING: text+="Loading achievement set..."; break;
    case RL_RA_NO_GAME: text+="No matching set for this disc."; break;
    default: text+="Offline. Check sign-in and connection."; break;
    }
    host_osd_push(text.c_str(),6000);
}
}
