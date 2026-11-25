// BloodLib - the 30 configuration definitions of the daemon (original: the table at 0x9F760).
// Six group headers (offset -1) and 24 options; the packed config prefix is 0x78 bytes.
#include "BloodLib.h"
#include "Daemon.h"
#include <stddef.h>

SOURCE_FILE("ConfigOptions.cpp");

namespace blood {

// Lock the frozen XmlConfigDef binary layout to the original daemon's table (image RVA 0x9F760):
// +0x10 = type (conversion id), +0x14 = flags (1 = required).
static_assert(offsetof(XmlConfigDef, offset) == 0x00, "XmlConfigDef ABI");
static_assert(offsetof(XmlConfigDef, name) == 0x08, "XmlConfigDef ABI");
static_assert(offsetof(XmlConfigDef, type) == 0x10, "XmlConfigDef ABI");
static_assert(offsetof(XmlConfigDef, flags) == 0x14, "XmlConfigDef ABI");
static_assert(offsetof(XmlConfigDef, description) == 0x20, "XmlConfigDef ABI");
static_assert(sizeof(XmlConfigDef) == 0x28, "XmlConfigDef ABI");

// XmlConfigDef field order is the original binary layout: {offset, name, type(+0x10), flags(+0x14),
// default, description}. These are the raw image pairs: root-path is (7, 1), worker-thread is
// (1, 0), and group headers are (0, 0).
const XmlConfigDef kDaemonConfigDefs[30] = {
    { -1, L"",          0, 0, NULL, L"path" },
    {  0, L"root-path", 7, 1, NULL, L"full root path" },
    {  8, L"data-path", 6, 1, NULL, L"full data path" },
    { 0x18, L"log-path", 7, 1, NULL, L"full log path" },
    { 0x20, L"config-path", 7, 1, NULL, L"full config path. (game-list.xml path)" },
    { 0x28, L"transaction-log-path", 7, 1, NULL, L"full transaction log directory" },
    { -1, L"",          0, 0, NULL, L"certification" },
    { 0x10, L"cert-file", 6, 1, NULL, L"certification file path" },
    { -1, L"",          0, 0, NULL, L"system configuration" },
    { 0x30, L"worker-thread", 1, 0, NULL, L"0 is system recommend" },
    { 0x34, L"max-world", 1, 0, NULL, L"0 means default internal session count" },
    { 0x38, L"dump-type", 1, 0, NULL, L"0: no dump, 1: minimal dump(default), 2: full dump" },
    { 0x3C, L"timer-interval", 1, 0, NULL, L"interval of timer(msec)" },
    { 0x40, L"timer-max-time", 1, 0, NULL, L"max time of timer(sec)" },
    { -1, L"",          0, 0, NULL, L"network configuration" },
    { 0x44, L"world-listen-port", 1, 0, NULL, L"world listen port" },
    { 0x48, L"infogate-listen-port", 1, 0, NULL, L"infogate listen port" },
    { 0x4C, L"manage-listen-port", 1, 0, NULL, L"management listen port" },
    { -1, L"",          0, 0, NULL, L"ranking service configuration" },
    { 0x50, L"service-world-id", 1, 1, NULL, L"service world id" },
    { 0x54, L"max-ranking-list-count-per-contents", 1, 0, NULL, L"max ranking list count per contents. 10 : default" },
    { 0x58, L"max-ranking-count", 1, 0, NULL, L"max ranking count" },
    { 0x5C, L"max-search-count-one-time", 1, 0, NULL, L"max search count one time(default 1000)" },
    { -1, L"",          0, 0, NULL, L"skiplistex configuration" },
    { 0x60, L"skip-list-ex-max-level", 1, 1, NULL, L"skip list ex max level" },
    { 0x64, L"skip-list-ex-prob", 1, 1, NULL, L"skip list ex prob" },
    { 0x68, L"skip-list-ex-max-node-count", 1, 0, NULL, L"skip list ex max node count" },
    { 0x6C, L"pc-list-hash-count", 1, 0, NULL, L"pc list hash count 10(default)" },
    { 0x70, L"ranking-list-update-period", 1, 0, NULL, L"ranking list update period 600000msec(default)" },
    { 0x74, L"accumulate-season-interim-score-period", 1, 0, NULL,
      L"accumulate season interim score period 600(sec)" },
};

} // namespace blood
