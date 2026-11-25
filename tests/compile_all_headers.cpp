// Compile-only check: every framework header must compile standalone and in any order.
#include "../RankingDaemon/src/BloodLib/BloodLib.h"
#include "../RankingDaemon/src/BloodLib/PacketFormat.h"
#include "../RankingDaemon/src/BloodLib/PacketBuffer.h"
#include "../RankingDaemon/src/BloodLib/PacketUtil.h"
#include "../RankingDaemon/src/BloodLib/FragmentPacket.h"
#include "../RankingDaemon/src/BloodLib/Packet.h"
#include "../RankingDaemon/src/BloodLib/PacketBufferHandler.h"
#include "../RankingDaemon/src/BloodLib/Channel.h"
#include "../RankingDaemon/src/BloodLib/Thread.h"
#include "../RankingDaemon/src/BloodLib/Timer.h"
#include "../RankingDaemon/src/BloodLib/DelayedRelease.h"
#include "../RankingDaemon/src/BloodLib/ThreadFreePacketPump.h"
#include "../RankingDaemon/src/BloodLib/Session.h"
#include "../RankingDaemon/src/BloodLib/Network.h"
#include "../RankingDaemon/src/BloodLib/Daemon.h"
#include "../RankingDaemon/src/BloodLib/Db.h"
#include "../RankingDaemon/src/BloodLib/XmlReader.h"
#include "../RankingDaemon/src/BloodLib/BsConsole.h"
#include "../RankingDaemon/src/Ranking/RankingTypes.h"
#include "../RankingDaemon/src/Ranking/SkipListEx.h"
#include "../RankingDaemon/src/Ranking/PlayerManager.h"
#include "../RankingDaemon/src/Ranking/RankingSeason.h"
#include "../RankingDaemon/src/Ranking/RankingList.h"
#include "../RankingDaemon/src/Ranking/RankingBoardManager.h"
#include "../RankingDaemon/src/Ranking/DataManager.h"
#include "../RankingDaemon/src/Ranking/RankingDB.h"

namespace blood {
// Layout facts the reconstruction relies on (compile-time checks).
static_assert(sizeof(Packet) == 32, "Packet is four pointers");
static_assert(PacketBuffer::kCapacity == 3998, "4000 minus the length word");
static_assert(sizeof(PacketUtil) >= 0xa4, "PacketUtil keeps the original fields");
} // namespace blood

#ifdef _MSC_VER
// Reference the virtual tables so that nothing is optimised away before the type checks.
void TouchAll();
void TouchAll() {
    blood::PacketComposer c(1, "hh");
    blood::Packet p; blood::Packet_Init(&p);
    blood::Session* s = NULL; (void)s;
    blood::Network* n = NULL; (void)n;
    (void)c; (void)p;
}
#endif
