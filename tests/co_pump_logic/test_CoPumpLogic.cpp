#include "CoPumpLogic.h"
#include <cstdio>
#include <cstring>
static int pass=0, fail=0;
#define CHECK(c) do{ if(c) pass++; else {fail++; printf("FAIL line %d: %s\n",__LINE__,#c);} }while(0)
static CoLogicInput in(bool have, int t, int sp=300, bool man=false, bool sf=false){ CoLogicInput i; i.haveTemp=have; i.tempTenths=t; i.setpointTenths=sp; i.manual=man; i.sensorFail=sf; return i; }
int main(){
  CoPumpLogic L; CoLogicParams P; uint32_t t=0;
  auto step=[&](uint32_t ms, CoLogicInput i){ t+=ms; L.update(t,i); };
  L.begin(P,0,0);
  // po restarcie: OFF do pierwszego odczytu
  step(1000,in(false,0)); CHECK(!L.pumpOn() && L.reason()==CoReason::Off);
  step(1000,in(true,250)); CHECK(!L.pumpOn());
  // temperatura >= nastawa -> ON
  step(1000,in(true,300)); CHECK(L.pumpOn() && L.reason()==CoReason::Temperature);
  // spadek: dopoki > nastawa-2K (>280) nadal ON
  step(1000,in(true,285)); CHECK(L.pumpOn() && L.reason()==CoReason::Temperature);
  step(1000,in(true,281)); CHECK(L.pumpOn());
  // 280 = granica: nie jest > 280, ale minimalny czas pracy (60 s od startu) jeszcze trwa
  step(1000,in(true,280)); CHECK(L.pumpOn() && L.reason()==CoReason::MinRun);
  step(60000,in(true,280)); CHECK(!L.pumpOn() && L.reason()==CoReason::Off);
  // brak minimalnego postoju: od razu ON gdy temp >= nastawa
  step(10,in(true,300)); CHECK(L.pumpOn());
  // reczne wlaczenie, potem wylaczenie przed 60 s -> MIN_RUN
  CoPumpLogic M; M.begin(P,0,0); uint32_t u=0;
  auto s2=[&](uint32_t ms, CoLogicInput i){ u+=ms; M.update(u,i); };
  s2(1000,in(true,200)); s2(1000,in(true,200,300,true)); CHECK(M.pumpOn() && M.reason()==CoReason::Manual);
  s2(10000,in(true,200)); CHECK(M.pumpOn() && M.reason()==CoReason::MinRun);
  s2(50001,in(true,200)); CHECK(!M.pumpOn());
  // manual ma pierwszenstwo przed temperatura i przed brakiem odczytu
  s2(1000,in(false,0,300,true)); CHECK(M.pumpOn() && M.reason()==CoReason::Manual);
  // awaria czujnika ma pierwszenstwo nad wszystkim
  s2(1000,in(false,0,300,false,true)); CHECK(M.pumpOn() && M.reason()==CoReason::SensorFail);
  s2(1000,in(true,200,300,true,true)); CHECK(M.reason()==CoReason::SensorFail);
  // powrot czujnika po awarii: minimalny czas pracy trzyma jeszcze pompe do 60 s od startu
  s2(1000,in(true,200)); CHECK(M.pumpOn() && M.reason()==CoReason::MinRun);
  s2(70000,in(true,200)); CHECK(!M.pumpOn());
  // zmiana nastawy w locie
  s2(1000,in(true,310,300)); CHECK(M.pumpOn());
  s2(1000,in(true,310,400)); CHECK(M.pumpOn() && M.reason()==CoReason::MinRun);   // 310 <= 400-20? tak, ale minRun
  s2(70000,in(true,310,400)); CHECK(!M.pumpOn());
  // przegrzanie: tylko flaga, z histereza
  CoPumpLogic O; O.begin(P,0,0); uint32_t o=0; auto s3=[&](uint32_t ms, CoLogicInput i){ o+=ms; O.update(o,i); };
  s3(1000,in(true,790,400)); CHECK(!O.overheat() && O.pumpOn() && O.reason()==CoReason::Temperature);
  s3(1000,in(true,800,400)); CHECK(O.overheat() && O.reason()==CoReason::Temperature);
  s3(1000,in(true,790,400)); CHECK(O.overheat());
  s3(1000,in(true,779,400)); CHECK(!O.overheat());
  s3(1000,in(false,0,400)); CHECK(!O.overheat());
  // ochrona przed zakleszczeniem: po 7 dobach bezczynnosci 60 s pracy
  CoPumpLogic A; A.begin(P,0,0); uint32_t a=0; auto s4=[&](uint32_t ms, CoLogicInput i){ a+=ms; A.update(a,i); };
  s4(1000,in(true,200));
  for (int d=0; d<7*24; d++) { s4(3600UL*1000UL,in(true,200)); if (d<7*24-1) { if (A.pumpOn()) { printf("za wczesnie d=%d\n",d); fail++; break; } } }
  CHECK(A.pumpOn() && A.reason()==CoReason::AntiSeize && A.idleSeconds()==0);
  s4(30000,in(true,200)); CHECK(A.pumpOn() && A.reason()==CoReason::AntiSeize);
  s4(30001,in(true,200)); CHECK(!A.pumpOn() && A.idleSeconds()<=1);
  // praca z innego powodu zeruje licznik
  CoPumpLogic B; B.begin(P,500000,0); uint32_t b=0; auto s5=[&](uint32_t ms, CoLogicInput i){ b+=ms; B.update(b,i); };
  s5(1000,in(false,0)); CHECK(!B.pumpOn() && B.idleSeconds()>=500000);   // bez odczytu ochrona nie startuje
  s5(1000,in(true,310)); CHECK(B.pumpOn() && B.reason()==CoReason::Temperature && B.idleSeconds()==0);
  // licznik wczytany z NVS bliski progu: ochrona startuje po pozostalym czasie, nie po pelnych 7 dobach
  CoPumpLogic C; C.begin(P,7*86400-5,0); uint32_t c=0; auto s6=[&](uint32_t ms, CoLogicInput i){ c+=ms; C.update(c,i); };
  s6(1000,in(true,200)); CHECK(!C.pumpOn()); s6(5000,in(true,200)); CHECK(C.pumpOn() && C.reason()==CoReason::AntiSeize);
  // ochrona nie przeszkadza awarii czujnika / manual: SENSOR_FAIL > MANUAL > ANTI_SEIZE
  CoPumpLogic D; D.begin(P,7*86400,0); uint32_t d2=0; auto s7=[&](uint32_t ms, CoLogicInput i){ d2+=ms; D.update(d2,i); };
  s7(1000,in(true,200,300,false,true)); CHECK(D.reason()==CoReason::SensorFail);
  // przepelnienie millis
  CoPumpLogic W; W.begin(P,0,0xFFFFFF00UL); uint32_t w=0xFFFFFF00UL; auto s8=[&](uint32_t ms, CoLogicInput i){ w+=ms; W.update(w,i); };
  s8(100,in(true,310)); CHECK(W.pumpOn()); s8(1000,in(true,200)); CHECK(W.pumpOn()&&W.reason()==CoReason::MinRun); s8(61000,in(true,200)); CHECK(!W.pumpOn());
  CHECK(strcmp(coReasonText(CoReason::AntiSeize),"ANTI_SEIZE")==0);
  printf("PASS %d FAIL %d\n",pass,fail); return fail?1:0;
}
