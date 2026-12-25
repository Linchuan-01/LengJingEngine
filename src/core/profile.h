#pragma once

#include <string>
#include <vector>

#include "src/core/json.h"

// A browser fingerprint profile: a JSON tree with a Chrome/Windows baseline.
struct Profile {
  Json root;

  Profile();
  Profile(const Profile&);
  Profile(Profile&&) noexcept;
  Profile& operator=(const Profile&);
  Profile& operator=(Profile&&) noexcept;
  ~Profile();

  static Profile Defaults();
  void Merge(const Json& overrides);
  // Re-derives UA-dependent fields (appVersion, UA-CH versions) after a merge.
  void Derive();
  const Json* Get(const std::string& dotted) const { return root.Find(dotted); }
  Json* Get(const std::string& dotted) { return root.Find(dotted); }

  std::string String(const std::string& dotted,
                     const std::string& def = "") const;
  double Number(const std::string& dotted, double def = 0.0) const;
  int64_t Integer(const std::string& dotted, int64_t def = 0) const;
  bool Boolean(const std::string& dotted, bool def = false) const;

  std::vector<std::string> Validate() const;
};
