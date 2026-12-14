#include "../programy/ustawienia/support_data.h"
#include <cassert>
#include <cstring>
#include <string>
#include <memory>
#include <cstdio>
int main(){
 auto c=std::make_unique<SupportData::Category>();
 const char* path="/dane/programisci/programisci.txt";
 std::string source="\xef\xbb\xbf  Anna Maria Żółć-Kępa \r\n\nŁukasz Ącki\n";
 bool missing=false,fail=false;
 auto size=[&](const char* p,uint32_t* n){assert(!strcmp(p,path));*n=source.size();return !missing;};
 auto read=[&](const char*,char* out,uint32_t n,size_t* got){memcpy(out,source.data(),n);*got=n;return !fail;};
 auto reload=[&](){return SupportData::reload_path(*c,path,size,read);};
 assert(reload());assert(c->count==2);assert(!strcmp(c->names[0],"Anna Maria Żółć-Kępa"));assert(!strcmp(c->names[1],"Łukasz Ącki"));
 for(int i=0;i<1000;++i){assert(reload());assert(c->count==2);}
 source="ą ć ę ł ń ó ś ź ż Ą Ć Ę Ł Ń Ó Ś Ź Ż\n";assert(reload());assert(c->count==1);
 source="";assert(reload());assert(c->count==0);
 missing=true;assert(!reload());missing=false;source="X";fail=true;assert(!reload());fail=false;
 source=std::string(SupportData::MaxFile+1,'x');assert(!reload());
 source="\xc0\xaf\n";assert(reload());assert(c->rejected==1 && c->count==0);
 source="New Name\r\n";assert(reload());assert(c->count==1);assert(!strcmp(c->names[0],"New Name"));
 auto testers=std::make_unique<SupportData::Category>();
 const char* tester_path="/dane/testerzy/testerzy.txt";
 source="\xef\xbb\xbf Jan Maria Łącki-Żółć\r\n\nĄdam Nowak\n";
 auto tester_size=[&](const char* p,uint32_t* n){assert(!strcmp(p,tester_path));*n=source.size();return true;};
 for(int i=0;i<1000;++i){assert(SupportData::reload_path(*testers,tester_path,tester_size,read));assert(testers->count==2);assert(!strcmp(testers->names[0],"Jan Maria Łącki-Żółć"));assert(c->count==1 && !strcmp(c->names[0],"New Name"));}
 source="Inny Tester\n";assert(SupportData::reload_path(*testers,tester_path,tester_size,read));assert(testers->count==1 && !strcmp(testers->names[0],"Inny Tester"));assert(!strcmp(c->names[0],"New Name"));
 printf("developers data PASS; persistent model %zu bytes; reload temporary <= %zu bytes\n",sizeof(*c),SupportData::MaxFile+sizeof(*c));
}
