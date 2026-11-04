#include "nox-types.h"
#include "NoxCompress.h"
#include <cstdlib>
#include <vector>
#include <cstring>
#include <cstdio>
static void checkAt(bool value, int line) { if (!value) { std::fprintf(stderr, "nox check failed at line %d\n", line); std::abort(); } }
#define check(value) checkAt((value), __LINE__)
int main() {
 std::vector<char> input(1000001, 'a'), packed(CalcNewSize(input.size())), output(input.size());
 Int n=packed.size(); check(CompressMemory(input.data(),input.size(),packed.data(),n));
 Int size=output.size(); check(DecompressMemory(packed.data(),n,output.data(),size));
 check(size==(Int)input.size() && output==input);
 size=-1; check(!DecompressMemory(packed.data(),n,output.data(),size) && size==0);
 size=output.size(); check(!DecompressMemory(packed.data(),-1,output.data(),size) && size==0);
 size=1; check(!DecompressMemory(packed.data(),n,output.data(),size) && size==0);
 size=output.size(); check(!DecompressMemory(packed.data(),n-1,output.data(),size));
 // Truncation inside the stream and too-small output (overrun) are rejected.
 size=output.size(); check(!DecompressMemory(packed.data(),n/2,output.data(),size));
 size=output.size()-1; check(!DecompressMemory(packed.data(),n,output.data(),size));
 // Trailing padding after the last block is ignored once the output is full.
 for (int pad : {1, 3, 64, 4096}) for (int fill : {0x00, 0xff, 0x5a}) {
  std::vector<char> padded(packed.begin(), packed.begin()+n);
  padded.insert(padded.end(), pad, (char)fill);
  std::vector<char> out(input.size());
  size=out.size(); check(DecompressMemory(padded.data(),padded.size(),out.data(),size));
  check(size==(Int)input.size() && out==input);
  // Padding does not mask truncation of the real data.
  std::vector<char> cut(packed.begin(), packed.begin()+n/2);
  cut.insert(cut.end(), pad, (char)fill);
  size=out.size(); check(!DecompressMemory(cut.data(),cut.size(),out.data(),size));
 }
 // A small multi-block-free input with padding as well.
 {
  const char text[]="padding tolerance check, padding tolerance check";
  std::vector<char> small(CalcNewSize(sizeof(text)) + 16);
  Int sn=small.size(); check(CompressMemory((void*)text,sizeof(text),small.data(),sn));
  small.resize(sn); small.push_back(0); small.push_back(0);
  char out[sizeof(text)]; size=sizeof(out);
  check(DecompressMemory(small.data(),small.size(),out,size) && size==(Int)sizeof(text) && !memcmp(out,text,sizeof(text)));
 }
 FILE *f=fopen("nox-test.nxz","wb"); unsigned raw=input.size();
 fwrite(&raw,4,1,f); fwrite(packed.data(),1,n,f); fclose(f);
 char src[]="nox-test.nxz", dst[]="nox-test.out";
 check(DecompressFile(src,dst));
 f=fopen(src,"ab"); fputc(0,f); fputc(0,f); fclose(f); check(DecompressFile(src,dst)); // padded file
 f=fopen(src,"wb"); fputc(0,f); fclose(f); check(!DecompressFile(src,dst));
 remove(src); remove(dst);
}
