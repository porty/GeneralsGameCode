#include "nox-types.h"
#include "NoxCompress.h"
#include <cstdlib>
#include <vector>
#include <cstring>
static void check(bool value) { if (!value) std::abort(); }
int main() {
 std::vector<char> input(1000001, 'a'), packed(CalcNewSize(input.size())), output(input.size());
 Int n=packed.size(); check(CompressMemory(input.data(),input.size(),packed.data(),n));
 Int size=output.size(); check(DecompressMemory(packed.data(),n,output.data(),size));
 check(size==(Int)input.size() && output==input);
 size=-1; check(!DecompressMemory(packed.data(),n,output.data(),size) && size==0);
 size=output.size(); check(!DecompressMemory(packed.data(),-1,output.data(),size) && size==0);
 size=1; check(!DecompressMemory(packed.data(),n,output.data(),size) && size==0);
 size=output.size(); check(!DecompressMemory(packed.data(),n-1,output.data(),size));
 FILE *f=fopen("nox-test.nxz","wb"); unsigned raw=input.size();
 fwrite(&raw,4,1,f); fwrite(packed.data(),1,n,f); fclose(f);
 char src[]="nox-test.nxz", dst[]="nox-test.out";
 check(DecompressFile(src,dst));
 f=fopen(src,"wb"); fputc(0,f); fclose(f); check(!DecompressFile(src,dst));
 remove(src); remove(dst);
}
