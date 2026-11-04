#include "lzhl.h"
#include <vector>
#include <fstream>
#include <string>
#include <cstdlib>
#include <cstdio>
static void require(bool ok) { if (!ok) std::abort(); }
int main(int argc, char** argv) {
 require(argc >= 2);
 const size_t sizes[] = {0, 19, 8192, 65535, 65536, 65537, 196731};
 for (unsigned pattern=0; pattern<3; ++pattern) {
  LZHL_CHANDLE c=LZHLCreateCompressor();
  LZHL_DHANDLE d=LZHLCreateDecompressor();
  unsigned state=0x12345678u;
  for(unsigned k=0;k<sizeof(sizes)/sizeof(sizes[0]);++k) {
   unsigned char* plain=new unsigned char[sizes[k]];
   std::vector<unsigned char> packed(LZHLCompressorCalcMaxBuf(sizes[k])), out(sizes[k]+1);
   for(size_t i=0;i<sizes[k];++i) {
    state=state*1664525u+1013904223u;
    plain[i]=pattern==0 ? 'A' : pattern==1 ? (unsigned char)(i%251) : (unsigned char)(state>>24);
   }
   size_t n=LZHLCompress(c,&packed[0],&plain[0],sizes[k]); packed.resize(n);
   std::string path=std::string(argv[1])+"/"+char('0'+pattern)+"-"+char('0'+k)+".lzhl";
   if(argc>2) { std::ofstream f(path.c_str(),std::ios::binary); f.write((char*)&packed[0],n); require(f.good()); }
   std::ifstream f(path.c_str(),std::ios::binary);
   std::vector<unsigned char> ref((std::istreambuf_iterator<char>(f)),std::istreambuf_iterator<char>());
   require(f.good() || f.eof()); require(ref==packed);
   size_t src=ref.size(), dst=sizes[k];
   require(LZHLDecompress(d,&out[0],&dst,&ref[0],&src)!=0);
   require(dst==0); require(src==0);
   for(size_t i=0;i<sizes[k];++i) require(out[i]==plain[i]);
   delete[] plain;
  }
  LZHLDestroyCompressor(c); LZHLDestroyDecompressor(d);
 }
 // Persistent streams with exact allocations, including tiny and ring-wrap blocks.
 for(unsigned pattern=0;pattern<3;++pattern) {
  LZHL_CHANDLE c=LZHLCreateCompressor();
  LZHL_DHANDLE d=LZHLCreateDecompressor();
  for(unsigned k=0;k<100;++k) {
   size_t size=k<33 ? k : 65536+(k%33);
   unsigned char* input=new unsigned char[size];
   for(size_t i=0;i<size;++i) input[i]=pattern==0 ? 'A' : pattern==1 ? (unsigned char)(i%251) : (unsigned char)((i*173+k*71)%256);
   std::vector<unsigned char> packed(LZHLCompressorCalcMaxBuf(size)), output(size+1);
   size_t src=LZHLCompress(c,&packed[0],input,size), dst=size;
   require(LZHLDecompress(d,&output[0],&dst,&packed[0],&src)!=0);
   require(src==0 && dst==0);
   for(size_t i=0;i<size;++i) require(input[i]==output[i]);
   delete[] input;
  }
  LZHLDestroyCompressor(c); LZHLDestroyDecompressor(d);
 }
 puts("21 Windows fixture comparisons and plaintext checks passed");
}
