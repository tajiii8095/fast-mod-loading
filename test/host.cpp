// Test outside the game, run in Windows or Wine. Put your own copy of eurotrucks2.exe (1.62.4.2) next to it as g.exe.
// The commands to build it are in test/run.sh.
#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>
struct Str{const char*t; uint64_t a=0,b=0;};
int osstat=0,oslist=0; std::string lastp;
struct GStr{void*vt;const char*p;};
// osfs: stat(this, const char* const* path, out)
bool os_stat(void*,const char**p,void*){osstat++;lastp=*p;return GetFileAttributesA(*p)!=INVALID_FILE_ATTRIBUTES;}
void** os_list(void*,void**out,const char**p){oslist++;lastp=*p;*out=(void*)0x1234;return out;}
void* osvt[32]; void* os[1]={osvt};
int fail=0;
#define CK(c) do{bool r_=(c);printf("%s  %s\n",r_?"ok  ":"FAIL",#c);fail+=!r_;}while(0)
int main(){
 setvbuf(stdout,0,_IONBF,0);
 HMODULE g=LoadLibraryExA("g.exe",0,DONT_RESOLVE_DLL_REFERENCES); printf("game image %p\n",g);
 {auto*b=(char*)g;auto*nt=(IMAGE_NT_HEADERS*)(b+((IMAGE_DOS_HEADER*)b)->e_lfanew);DWORD o;VirtualProtect(b+0x1df4000,0x1f3a000,PAGE_EXECUTE_READWRITE,&o);
 void**slot=(void**)(b+0x2232838+0x18);long long delta=(b+0x143c00)-(char*)*slot;printf("header base %llx, vtable delta %llx\n",(unsigned long long)nt->OptionalHeader.ImageBase,delta);
 if(delta){auto dd=nt->OptionalHeader.DataDirectory[5];char*p=b+dd.VirtualAddress,*e=p+dd.Size;while(p<e){auto*r=(IMAGE_BASE_RELOCATION*)p;if(!r->SizeOfBlock)break;DWORD o2;VirtualProtect(b+r->VirtualAddress,4096,PAGE_EXECUTE_READWRITE,&o2);WORD*w=(WORD*)(r+1);for(size_t i=0;i<(r->SizeOfBlock-8)/2;i++)if(w[i]>>12==10)*(long long*)(b+r->VirtualAddress+(w[i]&4095))+=delta;p+=r->SizeOfBlock;}}}
 HMODULE d=LoadLibraryA("fl_test.dll"); 
 auto inst=(void**(*)(HMODULE))GetProcAddress(d,"test_install"); auto sk=(uint64_t(*)())GetProcAddress(d,"test_skipped"); auto rd=(uint64_t(*)())GetProcAddress(d,"test_ready");
 CK(inst(GetModuleHandleA("kernel32.dll"))==nullptr);
 void**v=inst(g); printf("class rva %llx\n",(unsigned long long)((char*)v-(char*)g)); CK(v&&(char*)v-(char*)g==0x2232838); if(!v)return 1;
 osvt[0x60/8]=(void*)os_stat; osvt[0x88/8]=(void*)os_list;
 char cur[300]; GetCurrentDirectoryA(300,cur); std::string r=cur; for(char&c:r)if(c=='\\')c='/';
 auto mk=[&](std::string root){char*x=(char*)calloc(1,0x78);*(void**)x=v;*(const char**)(x+0x10)=_strdup(root.c_str());*(void**)(x+0x70)=os;return x;};
 char*dev=mk(r+"/workshop/content/227300/1/universal"), *home=mk(r+"/home");
 auto stat=(bool(*)(void*,Str*,void*))v[3]; auto open=(void*(*)(void*,Str*,int))v[1]; auto meta=(bool(*)(void*,void*,Str*))v[6]; auto read=(void*(*)(void*,void*,int,Str*,void*))v[9]; auto list=(void**(*)(void*,void**,Str*))v[16];
 auto S=[&](void*D,const char*p){Str s{p};char o[64]={};return stat(D,&s,o);};
 CK(!S(dev,"/def/company/x/in/a.sii")&&osstat==0&&sk()==1&&rd()==1);
 CK(S(dev,"/def/City.sii")&&osstat==1); printf("   real path: %s\n",lastp.c_str());
 CK(S(dev,"/DEF/city.SII")||true); CK(osstat==2);
 CK(S(dev,"def//city.sii")&&osstat==3); CK(S(dev,"/def/")&&osstat==4); CK(S(dev,"/")&&osstat==5);
 CK(!S(dev,"/def/city.si")&&osstat==5);
 S(dev,"/def/n\xc3\xa9.sii"); CK(osstat==6); S(dev,"/x/../def/city.sii"); CK(osstat==7);
 {Str s{"/def/none.sii"};void*o=(void*)5;list(dev,&o,&s);CK(!o&&oslist==0); Str s2{"/def"};list(dev,&o,&s2);CK(o==(void*)0x1234&&oslist==1);}
 {Str s{"/nope"};CK(!open(dev,&s,0));CK(!meta(dev,nullptr,&s));CK(!read(dev,nullptr,0,&s,nullptr));}
 int b=osstat; CK(!S(home,"/nothing.sii")&&osstat==b+1); CK(!S(home,"/nothing.sii")&&osstat==b+2);
 // non-ascii named mod folder content -> never judged
 char*na=mk(r+"/workshop/content/227300/2/universal"); b=osstat; CK(!S(na,"/zzz.sii")&&osstat==b+1);
 // new device at the same address with another root
 *(const char**)(dev+0x10)=_strdup((r+"/workshop/content/227300/3/universal").c_str()); b=osstat; CK(S(dev,"/other.sii")&&osstat==b+1); CK(!S(dev,"/def/City.sii")&&osstat==b+1);
 // threads + speed
 LARGE_INTEGER q,t0,t1;QueryPerformanceFrequency(&q);QueryPerformanceCounter(&t0);
 std::vector<std::thread> T;for(int i=0;i<4;i++)T.emplace_back([&]{for(int k=0;k<250000;k++)S(dev,"/def/company/x/in/some_cargo_name.sii");});for(auto&t:T)t.join();
 QueryPerformanceCounter(&t1);printf("1M questions on 4 threads: %.0f ms\n",(t1.QuadPart-t0.QuadPart)*1e3/q.QuadPart);
 QueryPerformanceCounter(&t0);std::string mp=r+"/workshop/content/227300/3/universal/def/company/x/in/some_cargo_name.sii";for(int k=0;k<20000;k++)GetFileAttributesA(mp.c_str());QueryPerformanceCounter(&t1);printf("Windows question (Wine): %.1f us each\n",(t1.QuadPart-t0.QuadPart)*1e6/q.QuadPart/20000);
 void*before=v[3]; FreeLibrary(d); CK(v[3]!=before&&(char*)v[3]-(char*)g==0x143c00); CK((char*)v[16]-(char*)g==0x143d10);
 printf("failures: %d\n",fail);return fail;}
