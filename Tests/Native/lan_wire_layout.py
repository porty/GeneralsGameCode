# Extract the production packed declaration without platform-dependent includes.
# Compile output with both native C++ and MinGW; Bool/int/enums match BaseTypes.h.
from pathlib import Path
s = Path('Core/GameEngine/Include/GameNetwork/LANAPI.h').read_text()
a = s.index('#pragma pack(push, 1)')
b = s.index('/**', s.index('static_assert(sizeof(LANMessage)'))
print('''#include <cstdint>
#include <cstddef>
using Int=int; using UnsignedInt=unsigned; using Bool=bool;
#define ARRAY_SIZE(a) (sizeof(a)/sizeof((a)[0]))
constexpr int MAX_LANAPI_PACKET_SIZE=476;
struct LANAPIInterface {enum ReturnType {RET_OK}; enum ChatType {LANCHAT_NORMAL};};''')
print(s[s.index('//static const Int'):s.index('struct LANMessage;')])
print(s[a:b])
print('''static_assert(sizeof(LANMessage)==471);
static_assert(offsetof(LANMessage,name)==4);
static_assert(offsetof(LANMessage,GameInfo)==34);
static_assert(offsetof(LANMessage,Chat.message)==72);''')
