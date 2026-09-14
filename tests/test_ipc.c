#include <assert.h>
#include <string.h>

#include "hikaru_core.h"
#include "hikaru_ipc.h"

static void test_ipc_commands(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "HEADLESS-1", 800, 600));
    assert(hikaru_state_add_view(&state, "terminal", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_state_set_mark(&state, "a", state.views[0].id));
    char reply[2048];
    assert(hikaru_ipc_handle_command(&state, NULL, "state", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "name=Hikaru") != NULL);
    assert(strstr(reply, "OK") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, "views", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "terminal") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, "focus", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "view=0") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, "views", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "minimized=0") != NULL);
    assert(strstr(reply, "content=none") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, "workspaces", reply, sizeof(reply)) > 0);
    assert(hikaru_ipc_handle_command(&state, NULL, "sheets", reply, sizeof(reply)) > 0);
    assert(hikaru_ipc_handle_command(&state, NULL, "marks", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "name=a") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, "security", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "capture_advertised=0") != NULL);
    assert(strstr(reply, "sandbox_filter=1") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, "views", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "scanout_candidate=0") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, "input", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "touches=") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, "renderer", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "scanout=0") != NULL);
    int result = hikaru_ipc_handle_command(&state, NULL, "reload", reply, sizeof(reply));
    assert((result & HIKARU_IPC_FLAG_RELOAD) != 0);
    assert((result & ~HIKARU_IPC_FLAG_MASK) < (int)sizeof(reply));
    assert(strstr(reply, "reload-requested") != NULL);
    result = hikaru_ipc_handle_command(&state, NULL, "lock", reply, sizeof(reply));
    assert((result & HIKARU_IPC_FLAG_LOCKER) != 0);
    assert((result & ~HIKARU_IPC_FLAG_MASK) == (int)strlen(reply));
    assert((result & ~HIKARU_IPC_FLAG_MASK) < 64);
    assert(state.lock == HIKARU_LOCK_NORMAL);
    result = hikaru_ipc_handle_command(&state, NULL, "not-a-command", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "ERR") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, "state", reply, 4) < 0);
}

int main(void) {
    test_ipc_commands();
    return 0;
}
