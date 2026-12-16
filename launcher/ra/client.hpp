#pragma once
#include "rcheevos/include/rc_client.h"
#include <string>

namespace Achievements {
struct Account {
    std::string username, token;
};
Account account();
bool forget();
bool remember(const rc_client_user_t& user);
rc_client_t* create(rc_client_read_memory_func_t read);
void pump();
void shutdown();
}
