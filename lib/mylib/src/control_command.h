#pragma once
#include <ArduinoJson.h>
#include <string.h>
// Same ownership semantics as relay.cpp: queries/unlock never take motion ownership.
inline uint8_t commandMotionMask(JsonDocument& d) {
  uint8_t mask=0;
  auto percent=[](JsonVariantConst v) { return v.is<int>() && v.as<int>()>=-100 && v.as<int>()<=100; };
  const char* named=d["climber_cmd"] | "";
  if (((!strcmp(named,"setspeed") || !strcmp(named,"setpower")) && percent(d["value"])) ||
      !strcmp(named,"relay_up") || !strcmp(named,"relay_down") || !strcmp(named,"relay_stop") ||
      percent(d["setspeed"]) || percent(d["setpower"])) mask|=1;
  for (const char* key : {"Climber","relay"}) {
    const char* value=d[key] | "";
    if (!strcmp(value,"up") || !strcmp(value,"down") || !strcmp(value,"stop")) mask|=1;
  }
  for (int i=1;i<=2;++i) {
    JsonVariantConst v=d[i==1?"ganzi1_distance":"ganzi2_distance"];
    if (v.isUnbound()) {
      JsonVariantConst selector=d["ganzi_id"];
      if (!(selector.isUnbound() ? i==2 : selector.is<int>() && selector.as<int>()==i)) continue;
      v=d["ganzi_distance"];
    }
    if (v.is<int>() && v.as<int>()>=-2) mask|=1<<i;
  }
  return mask;
}
inline bool webCommand(JsonDocument& input, JsonDocument& output, uint8_t& stopMask) {
  stopMask=0;
  for (JsonPair kv : input.as<JsonObject>())
    if (strcmp(kv.key().c_str(),"target") && strcmp(kv.key().c_str(),"action") && strcmp(kv.key().c_str(),"value")) return false;
  const char* target=input["target"] | "";
  const char* action=input["action"] | "";
  if (!strcmp(target,"climber")) {
    if (!strcmp(action,"stop")) { stopMask=1; return true; }
    if (!strcmp(action,"unlock") || !strcmp(action,"check")) { output["climber_cmd"]=action; return true; }
    if (strcmp(action,"speed") && strcmp(action,"power")) return false;
    if (!input["value"].is<int>() || input["value"].as<int>() < -100 || input["value"].as<int>() > 100) return false;
    output[!strcmp(action,"speed")?"setspeed":"setpower"]=input["value"];
    return true;
  }
  int index=!strcmp(target,"ganzi1")?1:!strcmp(target,"ganzi2")?2:0;
  if (!index) return false;
  if (!strcmp(action,"stop")) { stopMask=1<<index; return true; }
  if (!strcmp(action,"reset")) { output[index==1?"ganzi1_distance":"ganzi2_distance"]=-2; return true; }
  if (strcmp(action,"move") || !input["value"].is<int>() || input["value"].as<int>()<0 || input["value"].as<int>()>50) return false;
  output[index==1?"ganzi1_distance":"ganzi2_distance"]=input["value"];
  return true;
}
