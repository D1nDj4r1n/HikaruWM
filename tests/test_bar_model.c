/* hikaru-bar's model: Hikaru's inspection replies, zpool, and the route
 * tools' output into what the bar shows. Pure parsing; no sockets. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "bar/bar.h"

static const char state_reply[] =
    "name=Hikaru valid=1 lock=normal mode=resize clients=3 surfaces=3 views=4\nOK\n";
static const char focus_reply[] = "output=0 workspace=0 sheet=0 view=0 back=-1 workspace_back=-1\nOK\n";
static const char outputs_reply[] =
    "output id=0 name=DP-1 state=3 enabled=1 powered=1 2560x1080 scale=1.00 workspace=0 logical=0,0 2560x1080\n"
    "output id=1 name=eDP-1 state=3 enabled=1 powered=1 1920x1080 scale=1.00 workspace=1 logical=2560,0 1920x1080\n"
    "output id=2 name=HDMI-A-1 state=5 enabled=0 powered=1 1920x1080 scale=1.00 workspace=2 logical=0,0 0x0\n"
    "OK\n";
static const char workspaces_reply[] =
    "workspace id=0 name=default last_sheet=0\n"
    "workspace id=1 name=development last_sheet=3\n"
    "workspace id=2 name=research last_sheet=-1\n"
    "OK\n";
static const char sheets_reply[] =
    "sheet id=0 name=1 workspace=0 layout=split last_view=0\n"
    "sheet id=1 name=2 workspace=0 layout=split last_view=-1\n"
    "sheet id=2 name=3 workspace=0 layout=split last_view=1\n"
    "sheet id=3 name=1 workspace=1 layout=split last_view=2\n"
    "OK\n";
static const char views_reply[] =
    "view id=0 title=nvim%20notes%20%C5%BC%C3%B3%C5%82w%1B app=foot mapped=1 focused=1 minimized=0 ws=0 sheet=0 "
    "group=-1 arrange=1 geom=0,0 10x10 visible=1 content=none scanout_candidate=0 scratch=0 scratch_member=0 "
    "jail= jail_color=\n"
    "view id=1 title=jail=none%20jail app=firefox mapped=1 focused=0 minimized=0 ws=0 sheet=2 group=-1 arrange=0 "
    "geom=0,0 10x10 visible=0 content=none scanout_candidate=0 scratch=0 scratch_member=0 "
    "jail=web%20%25 jail_color=5f87af\n"
    "view id=2 title=build app=foot mapped=1 focused=0 minimized=0 ws=1 sheet=3 group=-1 arrange=0 "
    "geom=0,0 10x10 visible=1 content=none scanout_candidate=0 scratch=0 scratch_member=0\n"
    "view id=3 title=pad app=foot mapped=1 focused=0 minimized=0 ws=0 sheet=0 group=-1 arrange=1 "
    "geom=0,0 10x10 visible=0 content=none scanout_candidate=0 scratch=1 scratch_member=1\n"
    "view id=4 title=gone app=foot mapped=0 focused=0 minimized=0 ws=2 sheet=0 group=-1 arrange=0 "
    "geom=0,0 10x10 visible=0 content=none scanout_candidate=0 scratch=0 scratch_member=0\n"
    "OK\n";

/* The label of a window comes from Hikaru, and not from its title. */
/* A text on its way from one clipboard to another. */
static void test_carry(void) {
    struct bar_model model = {0};
#define CARRY(fields) \
    bar_model_from_ipc(&model, "name=Hikaru valid=1 lock=normal mode=normal primary=-1 " fields "\nOK\n", "", "", "", "", "")
    CARRY("carry=taken carry_length=42 carry_from=web%20%25 carry_from_color=5f87af");
    assert(model.carry_length == 42 && strcmp(model.carry_from, "web %") == 0 && model.carry_color == 0x5f87af);
    CARRY("carry=taken carry_length=7 carry_from= carry_from_color=");
    assert(model.carry_length == 7 && model.carry_from[0] == '\0' && model.carry_color == 0);
    /* Only while there is something to give. */
    CARRY("carry=given carry_length=42 carry_from=web carry_from_color=5f87af");
    assert(model.carry_length == 0 && model.carry_from[0] == '\0');
    CARRY("carry=taking carry_length=0 carry_from=web carry_from_color=5f87af");
    assert(model.carry_length == 0);
    CARRY("");
    assert(model.carry_length == 0);
#undef CARRY
}

static void test_jail(void) {
    struct bar_model model;
    memset(&model, 0x5a, sizeof(model));
    bar_model_from_ipc(&model, state_reply, "output=0 workspace=0 sheet=2 view=1 back=-1 workspace_back=-1\nOK\n",
        outputs_reply, workspaces_reply, sheets_reply, views_reply);
    assert(strcmp(model.title, "jail=none jail") == 0);
    assert(strcmp(model.jail, "web %") == 0 && model.jail_color == 0x5f87af);
    bar_model_from_ipc(&model, state_reply, focus_reply, outputs_reply, workspaces_reply, sheets_reply, views_reply);
    assert(model.jail[0] == '\0' && model.jail_color == 0);
}

static void test_ipc(void) {
    struct bar_model model;
    memset(&model, 0x5a, sizeof(model));
    bar_model_from_ipc(&model, state_reply, focus_reply, outputs_reply, workspaces_reply, sheets_reply,
        views_reply);
    assert(strcmp(model.mode, "resize") == 0);
    assert(model.workspace_count == 3);
    assert(strcmp(model.workspaces[1].name, "development") == 0);
    assert(model.focused_workspace == 0);
    /* default: nvim and Firefox; the hidden scratchpad window and the
     * unmapped one are not counted. */
    assert(model.workspaces[0].windows == 2);
    assert(model.workspaces[1].windows == 1);
    assert(model.workspaces[2].windows == 0);
    assert(model.workspaces[0].shown && model.workspaces[1].shown && !model.workspaces[2].shown);
    assert(model.sheet_count == 3 && model.focused_sheet == 0);
    assert(model.sheet_used[0] && !model.sheet_used[1] && model.sheet_used[2]);
    assert(model.scratch_hidden == 1 && !model.scratch_shown);
    assert(model.has_window && model.arrange == 1);
    /* Percent-decoded UTF-8; the escape byte becomes a space. */
    assert(strcmp(model.title, "nvim notes \xc5\xbc\xc3\xb3\xc5\x82w ") == 0);
    assert(strcmp(model.app, "foot") == 0);

    /* The sheets of another workspace, and no window in focus. */
    bar_model_from_ipc(&model, state_reply, "output=1 workspace=1 sheet=3 view=-1\nOK\n", outputs_reply,
        workspaces_reply, sheets_reply, views_reply);
    assert(model.focused_workspace == 1 && model.sheet_count == 1 && model.focused_sheet == 0);
    assert(model.sheet_used[0] && !model.has_window && model.title[0] == '\0');

    /* Garbage and empty replies leave a valid, empty model. */
    bar_model_from_ipc(&model, "", "garbage\n", "output id=x enabled=1 workspace=99\n",
        "workspace name=\n", "sheet workspace=-5\n", "view mapped=1 ws=77 sheet=99999\n");
    assert(model.workspace_count == 1 && model.focused_workspace == 0);
    assert(strcmp(model.mode, "normal") == 0 && !model.has_window);
    assert(model.sheet_count == 0);
}

static void test_tools(void) {
    struct bar_model model = {0};
    bar_model_zfs(&model, "zroot\tONLINE\t42%\nbackup\tONLINE\t81%\n");
    assert(model.zfs == BAR_ZFS_ONLINE && model.zfs_capacity == 81);
    bar_model_zfs(&model, "zroot\tONLINE\t42%\nbackup\tDEGRADED\t20%\n");
    assert(model.zfs == BAR_ZFS_DEGRADED && model.zfs_capacity == 42);
    bar_model_zfs(&model, "zroot\tSUSPENDED\t-\n");
    assert(model.zfs == BAR_ZFS_FAULTED);
    bar_model_zfs(&model, "");
    assert(model.zfs == BAR_ZFS_NONE);

    char iface[32];
    /* sbin/route/route.c prints "  interface: %s". */
    bar_route_get_interface("   route to: default\ndestination: default\n       mask: default\n"
        "    gateway: 192.168.1.1\n        fib: 0\n  interface: wlan0\n      flags: <UP,GATEWAY,DONE,STATIC>\n",
        iface, sizeof(iface));
    assert(strcmp(iface, "wlan0") == 0);
    bar_route_get_interface("route: route has not been found\n", iface, sizeof(iface));
    assert(iface[0] == '\0');
    bar_proc_route_interface(
        "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\t\tMTU\tWindow\tIRTT\n"
        "eth0\t0002000A\t00000000\t0001\t0\t0\t100\t00FFFFFF\t0\t0\t0\n"
        "eth0\t00000000\t0100000A\t0003\t0\t0\t100\t00000000\t0\t0\t0\n", iface, sizeof(iface));
    assert(strcmp(iface, "eth0") == 0);
    bar_proc_route_interface("Iface\tDestination\n", iface, sizeof(iface));
    assert(iface[0] == '\0');

    char decoded[8];
    bar_decode("ab%2", 4, decoded, sizeof(decoded));
    assert(strcmp(decoded, "ab%2") == 0);
    bar_decode("%41%42%43%44%45%46%47%48", 24, decoded, sizeof(decoded));
    assert(strcmp(decoded, "ABCDEFG") == 0);
}

int main(void) {
    test_ipc();
    test_jail();
    test_carry();
    test_tools();
    return 0;
}
