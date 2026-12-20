/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "rtsdebug/debug.h"
#include "internal.h"
#include "internal_io.h"
#include <new>
#include <execinfo.h>
#include <dlfcn.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

void DebugInternalAssert(const char *file, int line, const char *expr)
{
  fprintf(stderr,"Internal assertion failed at %s:%d: %s\n",file,line,expr);
  abort();
}
void *DebugAllocMemory(unsigned bytes)
{
  void *p=malloc(bytes ? bytes : 1);
  if (!p) { fputs("Debug allocation failed\n",stderr); abort(); }
  return p;
}
void *DebugReAllocMemory(void *old, unsigned bytes)
{
  if (!bytes) { free(old); return nullptr; }
  void *p=realloc(old,bytes);
  if (!p) { fputs("Debug reallocation failed\n",stderr); abort(); }
  return p;
}
void DebugFreeMemory(void *p) { free(p); }

DebugIOCon::DebugIOCon(): m_allocatedConsole(false), m_inputUsed(0), m_inputRead(0) {}
DebugIOCon::~DebugIOCon() {}
// Do not consume input belonging to the hosting terminal/application.
int DebugIOCon::Read(char *, int) { return 0; }
void DebugIOCon::Write(StringType type, const char *, const char *text)
{
  if (type!=StructuredCmdReply && text) fputs(text,stderr);
  fflush(stderr);
}
void DebugIOCon::Execute(Debug &dbg, const char *cmd, bool, unsigned, const char * const *)
{
  if (!cmd || strcmp(cmd,"help")==0)
    dbg << "Native console writes to stderr; interactive input is unavailable.\n";
}
DebugIOInterface *DebugIOCon::Create()
{ return new (DebugAllocMemory(sizeof(DebugIOCon))) DebugIOCon; }
void DebugIOCon::Delete() { this->~DebugIOCon(); DebugFreeMemory(this); }
void DebugIOOds::Write(StringType type, const char *, const char *text)
{
  if (type!=StructuredCmdReply && text) fputs(text,stderr);
  fflush(stderr);
}
DebugIOInterface *DebugIOOds::Create()
{ return new (DebugAllocMemory(sizeof(DebugIOOds))) DebugIOOds; }
void DebugIOOds::Delete() { this->~DebugIOOds(); DebugFreeMemory(this); }

DebugStackwalk::DebugStackwalk() {}
DebugStackwalk::~DebugStackwalk() {}
void *DebugStackwalk::GetDbghelpHandle() { return nullptr; }
bool DebugStackwalk::IsOldDbghelp() { return false; }
DebugStackwalk::Signature::Signature(const Signature &s) { *this=s; }
DebugStackwalk::Signature &DebugStackwalk::Signature::operator=(const Signature &s)
{
  m_numAddr=s.m_numAddr;
  memcpy(m_addr,s.m_addr,m_numAddr*sizeof(m_addr[0]));
  return *this;
}
DebugAddress DebugStackwalk::Signature::GetAddress(int n) const
{ return n>=0 && static_cast<unsigned>(n)<m_numAddr ? m_addr[n] : 0; }
int DebugStackwalk::StackWalk(Signature &s, _CONTEXT *ctx)
{
  s.m_numAddr=0;
  // Windows CPU contexts cannot be interpreted here.
  if (ctx) return 0;
  void *addresses[Signature::MAX_ADDR];
  const int count=backtrace(addresses,Signature::MAX_ADDR);
  for (int i=0;i<count;++i) s.m_addr[s.m_numAddr++]=reinterpret_cast<DebugAddress>(addresses[i]);
  return count;
}
void DebugStackwalk::Signature::GetSymbol(DebugAddress addr, char *buf, unsigned size)
{
  Dl_info info{};
  dladdr(reinterpret_cast<void *>(addr),&info);
  snprintf(buf,size,"%p %s %s",reinterpret_cast<void *>(addr),
      info.dli_fname ? info.dli_fname : "?",info.dli_sname ? info.dli_sname : "?");
}
void DebugStackwalk::Signature::GetSymbol(DebugAddress addr,
    char *mod, unsigned modSize, unsigned *relMod,
    char *sym, unsigned symSize, unsigned *relSym,
    char *file, unsigned fileSize, unsigned *line, unsigned *relLine)
{
  Dl_info info{};
  dladdr(reinterpret_cast<void *>(addr),&info);
  if (mod && modSize) snprintf(mod,modSize,"%s",info.dli_fname ? info.dli_fname : "?");
  if (sym && symSize) snprintf(sym,symSize,"%s",info.dli_sname ? info.dli_sname : "?");
  // No source-line resolver; do not present a module name as a source file.
  if (file && fileSize) *file=0;
  if (line) *line=0;
  if (relLine) *relLine=0;
  const auto offset=[addr](void *base) -> unsigned {
    if (!base) return 0;
    const auto delta=addr-reinterpret_cast<DebugAddress>(base);
    return delta<=0xffffffffu ? static_cast<unsigned>(delta) : 0;
  };
  if (relMod) *relMod=offset(info.dli_fbase);
  if (relSym) *relSym=offset(info.dli_saddr);
}
Debug &operator<<(Debug &dbg, const DebugStackwalk::Signature &s)
{
  for (unsigned i=0;i<s.Size();++i) {
    char text[512];
    DebugStackwalk::Signature::GetSymbol(s.GetAddress(i),text,sizeof(text));
    dbg << text << "\n";
  }
  return dbg;
}
