// Included by dom.cc: selectors, HTML parser, serialization, URL resolution.

namespace {

bool StartsWith(const std::string& value, const std::string& prefix) {
  return value.size() >= prefix.size() &&
         value.compare(0, prefix.size(), prefix) == 0;
}

std::vector<std::string> SplitClass(const std::string& value) {
  std::vector<std::string> out;
  size_t start = 0;
  while (start <= value.size()) {
    size_t end = value.find_first_of(" \t\r\n", start);
    if (end == std::string::npos) end = value.size();
    if (end > start) out.push_back(value.substr(start, end - start));
    if (end == value.size()) break;
    start = end + 1;
  }
  return out;
}

std::string JoinClass(const std::vector<std::string>& classes) {
  std::string out;
  for (const auto& c : classes) {
    if (!out.empty()) out.push_back(' ');
    out += c;
  }
  return out;
}

bool HasClass(const std::string& value, const std::string& name) {
  for (const auto& c : SplitClass(value)) {
    if (c == name) return true;
  }
  return false;
}

DomNode* PreviousElementSibling(DomNode* node) {
  if (!node || !node->parent) return nullptr;
  DomNode* prev = nullptr;
  for (const auto& child : node->parent->children) {
    if (child.get() == node) return prev;
    if (child->type == DomNodeType::kElement) prev = child.get();
  }
  return nullptr;
}

DomNode* NextElementSibling(DomNode* node) {
  if (!node || !node->parent) return nullptr;
  bool seen = false;
  for (const auto& child : node->parent->children) {
    if (seen && child->type == DomNodeType::kElement) return child.get();
    if (child.get() == node) seen = true;
  }
  return nullptr;
}

int ElementIndex(DomNode* node) {
  if (!node || !node->parent) return -1;
  int index = 0;
  for (const auto& child : node->parent->children) {
    if (child->type != DomNodeType::kElement) continue;
    ++index;
    if (child.get() == node) return index;
  }
  return -1;
}

std::string Attr(const DomNode* node, const std::string& name) {
  if (!node) return std::string();
  auto it = node->attrs.find(name);
  return it == node->attrs.end() ? std::string() : it->second;
}

bool MatchCompound(const DomNode* node, const std::string& compound) {
  if (!node || node->type != DomNodeType::kElement) return false;
  if (compound.empty() || compound == "*") return true;

  size_t i = 0;
  if (i < compound.size() && compound[i] != '#' && compound[i] != '.' &&
      compound[i] != '[' && compound[i] != ':') {
    size_t end = i;
    while (end < compound.size() && compound[end] != '#' &&
           compound[end] != '.' && compound[end] != '[' &&
           compound[end] != ':') {
      ++end;
    }
    const std::string tag = Lower(compound.substr(i, end - i));
    if (tag != "*" && node->tag != tag) return false;
    i = end;
  }

  while (i < compound.size()) {
    const char c = compound[i];
    if (c == '#') {
      const size_t end = compound.find_first_of("#.[:", i + 1);
      const std::string id = compound.substr(
          i + 1, end == std::string::npos ? std::string::npos : end - i - 1);
      if (Attr(node, "id") != id) return false;
      i = end == std::string::npos ? compound.size() : end;
    } else if (c == '.') {
      const size_t end = compound.find_first_of("#.[:", i + 1);
      const std::string cls = compound.substr(
          i + 1, end == std::string::npos ? std::string::npos : end - i - 1);
      if (!HasClass(Attr(node, "class"), cls)) return false;
      i = end == std::string::npos ? compound.size() : end;
    } else if (c == '[') {
      const size_t end = compound.find(']', i + 1);
      if (end == std::string::npos) return false;
      const std::string body = compound.substr(i + 1, end - i - 1);
      const size_t eq = body.find('=');
      const std::string name =
          Lower(Trim(eq == std::string::npos ? body : body.substr(0, eq)));
      std::string expected =
          eq == std::string::npos ? "" : Trim(body.substr(eq + 1));
      if (expected.size() >= 2 &&
          ((expected.front() == '"' && expected.back() == '"') ||
           (expected.front() == '\'' && expected.back() == '\''))) {
        expected = expected.substr(1, expected.size() - 2);
      }
      auto it = node->attrs.find(name);
      if (it == node->attrs.end()) return false;
      if (eq != std::string::npos && it->second != expected) return false;
      i = end + 1;
    } else if (c == ':') {
      const size_t end = compound.find_first_of("#.[:", i + 1);
      const std::string pseudo = Lower(compound.substr(
          i + 1, end == std::string::npos ? std::string::npos : end - i - 1));
      if (pseudo == "first-child") {
        if (ElementIndex(const_cast<DomNode*>(node)) != 1) return false;
      } else if (pseudo == "last-child") {
        DomNode* parent = node->parent;
        if (!parent) return false;
        DomNode* last = nullptr;
        for (const auto& child : parent->children) {
          if (child->type == DomNodeType::kElement) last = child.get();
        }
        if (last != node) return false;
      } else if (StartsWith(pseudo, "nth-child(")) {
        const std::string num = pseudo.substr(10, pseudo.size() - 11);
        const int index = ElementIndex(const_cast<DomNode*>(node));
        if (index <= 0 || index != std::atoi(num.c_str())) return false;
      } else if (StartsWith(pseudo, "not(") && !pseudo.empty() &&
                 pseudo.back() == ')') {
        const std::string inner = pseudo.substr(4, pseudo.size() - 5);
        if (MatchCompound(node, inner)) return false;
      }
      i = end == std::string::npos ? compound.size() : end;
    } else {
      ++i;
    }
  }
  return true;
}

struct SelectorGroup {
  std::vector<std::string> parts;
  std::vector<char> combinators;
};

std::vector<SelectorGroup> ParseSelector(const std::string& selector) {
  std::vector<SelectorGroup> groups;
  size_t group_start = 0;
  while (group_start <= selector.size()) {
    size_t comma = selector.find(',', group_start);
    if (comma == std::string::npos) comma = selector.size();
    SelectorGroup group;
    size_t i = group_start;
    while (i < comma) {
      while (i < comma &&
             std::isspace(static_cast<unsigned char>(selector[i]))) {
        ++i;
      }
      if (i >= comma) break;
      if (selector[i] == '>' || selector[i] == '+' || selector[i] == '~') {
        if (!group.parts.empty()) group.combinators.push_back(selector[i]);
        ++i;
        continue;
      }
      const size_t begin = i;
      while (i < comma &&
             !std::isspace(static_cast<unsigned char>(selector[i])) &&
             selector[i] != '>' && selector[i] != '+' && selector[i] != '~') {
        ++i;
      }
      if (i > begin) {
        if (!group.parts.empty() &&
            group.combinators.size() + 1 == group.parts.size()) {
          group.combinators.push_back(' ');
        }
        group.parts.push_back(selector.substr(begin, i - begin));
      }
    }
    if (!group.parts.empty()) groups.push_back(std::move(group));
    if (comma == selector.size()) break;
    group_start = comma + 1;
  }
  return groups;
}

bool MatchGroup(DomNode* node, const SelectorGroup& group, int index) {
  if (index < 0) return true;
  if (!MatchCompound(node, group.parts[static_cast<size_t>(index)])) {
    return false;
  }
  if (index == 0) return true;
  const char comb = group.combinators[static_cast<size_t>(index - 1)];
  if (comb == '>') {
    return node->parent && node->parent->type == DomNodeType::kElement &&
           MatchGroup(node->parent, group, index - 1);
  }
  if (comb == '+') {
    DomNode* prev = PreviousElementSibling(node);
    return prev && MatchGroup(prev, group, index - 1);
  }
  if (comb == '~') {
    for (DomNode* prev = PreviousElementSibling(node); prev;
         prev = PreviousElementSibling(prev)) {
      if (MatchGroup(prev, group, index - 1)) return true;
    }
    return false;
  }
  for (DomNode* parent = node->parent; parent; parent = parent->parent) {
    if (parent->type != DomNodeType::kElement) continue;
    if (MatchGroup(parent, group, index - 1)) return true;
  }
  return false;
}

bool Matches(DomNode* node, const std::string& selector) {
  for (const auto& group : ParseSelector(selector)) {
    if (!group.parts.empty() &&
        MatchGroup(node, group, static_cast<int>(group.parts.size()) - 1)) {
      return true;
    }
  }
  return false;
}

void CollectElements(DomNode* root, std::vector<DomNode*>* out) {
  for (const auto& child : root->children) {
    if (child->type == DomNodeType::kElement) out->push_back(child.get());
    CollectElements(child.get(), out);
  }
}

DomNode* FindFirstById(DomNode* root, const std::string& id) {
  for (const auto& child : root->children) {
    if (child->type == DomNodeType::kElement &&
        Attr(child.get(), "id") == id) {
      return child.get();
    }
    if (DomNode* found = FindFirstById(child.get(), id)) return found;
  }
  return nullptr;
}

struct Parser {
  DomRuntime* rt = nullptr;
  const std::string* html = nullptr;
  size_t pos = 0;
  bool full = false;
  std::vector<DomNode*> stack;

  DomDocument* doc() const { return rt->document(); }
  DomNode* current() const {
    return stack.empty() ? doc()->body : stack.back();
  }

  bool At(const std::string& prefix, size_t at) const {
    return at + prefix.size() <= html->size() &&
           html->compare(at, prefix.size(), prefix) == 0;
  }

  void Parse(DomNode* parent, const std::string& source, bool is_full) {
    html = &source;
    pos = 0;
    full = is_full;
    stack.clear();
    stack.push_back(parent);
    if (full) {
      stack.clear();
      stack.push_back(doc()->head ? doc()->head : parent);
    }
    while (pos < source.size()) {
      if (source[pos] != '<') {
        const size_t next = source.find('<', pos);
        const size_t end = next == std::string::npos ? source.size() : next;
        const std::string text = DecodeEntities(source.substr(pos, end - pos));
        if (!text.empty() && current() &&
            current()->type != DomNodeType::kDocument) {
          auto node = std::make_unique<DomNode>();
          node->type = DomNodeType::kText;
          node->runtime = rt;
          node->data = text;
          current()->Append(std::move(node));
        }
        pos = end;
        continue;
      }
      if (At("<!--", pos)) {
        const size_t end = source.find("-->", pos + 4);
        const size_t stop = end == std::string::npos ? source.size() : end;
        auto node = std::make_unique<DomNode>();
        node->type = DomNodeType::kComment;
        node->runtime = rt;
        node->data = source.substr(pos + 4, stop - pos - 4);
        current()->Append(std::move(node));
        pos = end == std::string::npos ? source.size() : end + 3;
        continue;
      }
      if (At("<!", pos) || At("<?", pos)) {
        const size_t end = source.find('>', pos);
        pos = end == std::string::npos ? source.size() : end + 1;
        continue;
      }
      if (At("</", pos)) {
        const size_t end = source.find('>', pos);
        const std::string name =
            Lower(Trim(source.substr(pos + 2,
                                     end == std::string::npos
                                         ? std::string::npos
                                         : end - pos - 2)));
        if (full && name == "head") {
          stack.clear();
          stack.push_back(doc()->body ? doc()->body : parent);
        } else if (full && name == "body") {
          stack.clear();
          stack.push_back(doc()->html ? doc()->html : parent);
        } else {
          for (size_t i = stack.size(); i > 1; --i) {
            if (stack[i - 1]->tag == name) {
              stack.resize(i - 1);
              break;
            }
          }
        }
        pos = end == std::string::npos ? source.size() : end + 1;
        continue;
      }

      size_t i = pos + 1;
      while (i < source.size() &&
             (std::isalnum(static_cast<unsigned char>(source[i])) ||
              source[i] == '-' || source[i] == ':')) {
        ++i;
      }
      const std::string tag = Lower(source.substr(pos + 1, i - pos - 1));
      if (tag.empty()) {
        ++pos;
        continue;
      }
      std::map<std::string, std::string> attrs;
      bool self_closing = false;
      while (i < source.size() && source[i] != '>') {
        while (i < source.size() &&
               std::isspace(static_cast<unsigned char>(source[i]))) {
          ++i;
        }
        if (i < source.size() && source[i] == '/') {
          self_closing = true;
          ++i;
          continue;
        }
        if (i >= source.size() || source[i] == '>') break;
        const size_t name_start = i;
        while (i < source.size() &&
               !std::isspace(static_cast<unsigned char>(source[i])) &&
               source[i] != '=' && source[i] != '>' && source[i] != '/') {
          ++i;
        }
        const std::string name =
            Lower(source.substr(name_start, i - name_start));
        while (i < source.size() &&
               std::isspace(static_cast<unsigned char>(source[i]))) {
          ++i;
        }
        std::string value;
        if (i < source.size() && source[i] == '=') {
          ++i;
          while (i < source.size() &&
                 std::isspace(static_cast<unsigned char>(source[i]))) {
            ++i;
          }
          if (i < source.size() && (source[i] == '"' || source[i] == '\'')) {
            const char quote = source[i++];
            const size_t value_start = i;
            while (i < source.size() && source[i] != quote) ++i;
            value = source.substr(value_start, i - value_start);
            if (i < source.size()) ++i;
          } else {
            const size_t value_start = i;
            while (i < source.size() &&
                   !std::isspace(static_cast<unsigned char>(source[i])) &&
                   source[i] != '>') {
              ++i;
            }
            value = source.substr(value_start, i - value_start);
          }
        }
        if (!name.empty()) attrs[name] = DecodeEntities(value);
      }
      if (i < source.size() && source[i] == '>') ++i;
      pos = i;

      if (tag == "html") {
        if (full) {
          stack.clear();
          stack.push_back(doc()->head ? doc()->head : doc()->html);
        }
        continue;
      }
      if (full && tag == "head") {
        stack.clear();
        stack.push_back(doc()->head ? doc()->head : parent);
        continue;
      }
      if (full && tag == "body") {
        stack.clear();
        stack.push_back(doc()->body ? doc()->body : parent);
        continue;
      }
      if (full && current() == doc()->head && !IsHeadTag(tag) &&
          tag != "script") {
        stack.clear();
        stack.push_back(doc()->body ? doc()->body : parent);
      }

      auto element = std::make_unique<DomNode>();
      element->type = DomNodeType::kElement;
      element->runtime = rt;
      element->tag = tag;
      element->attrs = std::move(attrs);
      DomNode* raw = current()->Append(std::move(element));
      if (tag == "head") doc()->head = raw;
      if (tag == "body") doc()->body = raw;

      if (tag == "script" || tag == "style") {
        const std::string close = "</" + tag;
        const std::string lowered = Lower(source);
        size_t close_pos = pos;
        while (close_pos < source.size()) {
          const size_t found = lowered.find(close, close_pos);
          if (found == std::string::npos) {
            close_pos = source.size();
            break;
          }
          const size_t after = found + close.size();
          if (after < source.size() &&
              (std::isalnum(static_cast<unsigned char>(source[after])) ||
               source[after] == '-')) {
            close_pos = after;
            continue;
          }
          close_pos = found;
          break;
        }
        const size_t text_end =
            close_pos >= source.size() ? source.size() : close_pos;
        if (text_end > pos) {
          auto text = std::make_unique<DomNode>();
          text->type = DomNodeType::kText;
          text->runtime = rt;
          text->data = source.substr(pos, text_end - pos);
          raw->Append(std::move(text));
        }
        pos = close_pos;
        if (pos < source.size()) {
          const size_t end = source.find('>', pos);
          pos = end == std::string::npos ? source.size() : end + 1;
        }
        if (tag == "script") rt->ExecuteScript(raw);
        continue;
      }

      if (!self_closing && !IsVoidTag(tag)) {
        stack.push_back(raw);
      }
    }
  }
};

}  // namespace

std::string DomRuntime::ResolveUrl(const std::string& base,
                                   const std::string& relative) {
  if (relative.empty()) return base;
  if (relative.find("://") != std::string::npos ||
      StartsWith(relative, "data:") || StartsWith(relative, "blob:") ||
      StartsWith(relative, "about:") || StartsWith(relative, "javascript:")) {
    return relative;
  }
  if (StartsWith(relative, "http://") || StartsWith(relative, "https://") ||
      StartsWith(relative, "//")) {
    if (StartsWith(relative, "//")) {
      const size_t colon = base.find(':');
      return colon == std::string::npos ? "https:" + relative
                                        : base.substr(0, colon + 1) + relative;
    }
    return relative;
  }
  const size_t scheme = base.find("://");
  if (scheme == std::string::npos) return relative;
  const size_t path_start = base.find('/', scheme + 3);
  const std::string origin =
      path_start == std::string::npos ? base : base.substr(0, path_start);
  if (relative[0] == '/') return origin + relative;
  std::string dir = path_start == std::string::npos ? "/" : base.substr(path_start);
  const size_t slash = dir.find_last_of('/');
  dir = slash == std::string::npos ? "/" : dir.substr(0, slash + 1);
  const std::string result = dir + relative;
  std::vector<std::string> parts;
  size_t start = 0;
  while (start <= result.size()) {
    size_t end = result.find('/', start);
    if (end == std::string::npos) end = result.size();
    const std::string part = result.substr(start, end - start);
    if (part == "..") {
      if (!parts.empty()) parts.pop_back();
    } else if (part != "." && !part.empty()) {
      parts.push_back(part);
    }
    if (end == result.size()) break;
    start = end + 1;
  }
  std::string normalized;
  for (const auto& part : parts) normalized += "/" + part;
  if (normalized.empty()) normalized = "/";
  return origin + normalized;
}

void DomRuntime::Serialize(DomNode* node, std::string* out) const {
  if (!node) return;
  switch (node->type) {
    case DomNodeType::kText:
      *out += EscapeHtml(node->data, false);
      return;
    case DomNodeType::kComment:
      *out += "<!--" + node->data + "-->";
      return;
    case DomNodeType::kDocument:
    case DomNodeType::kFragment:
      for (const auto& child : node->children) Serialize(child.get(), out);
      return;
    case DomNodeType::kElement:
      break;
  }
  *out += "<" + node->tag;
  for (const auto& kv : node->attrs) {
    *out += " " + kv.first + "=\"" + EscapeHtml(kv.second, true) + "\"";
  }
  *out += ">";
  if (IsVoidTag(node->tag)) return;
  for (const auto& child : node->children) Serialize(child.get(), out);
  *out += "</" + node->tag + ">";
}

void DomRuntime::ParseInto(DomNode* parent, const std::string& html,
                           bool fragment) {
  Parser parser;
  parser.rt = this;
  parser.Parse(parent, html, !fragment);
}

bool DomRuntime::IsNodeConnected(const DomNode* node) const {
  if (!node || !doc_) return false;
  for (const DomNode* n = node; n; n = n->parent) {
    if (n == &doc_->root) return true;
  }
  return false;
}

void DomRuntime::ExecuteDynamicScriptNow(DomNode* script) {
  if (!script || script->type != DomNodeType::kElement ||
      script->tag != "script" || script->script_started) {
    return;
  }
  if (!env_ || !env_->real_network || !env_->net || suppress_scripts_ ||
      !IsNodeConnected(script)) {
    return;
  }
  script->script_started = true;

  std::string type = Lower(Attr(script, "type"));
  size_t begin = type.find_first_not_of(" \t\r\n");
  size_t end = type.find_last_not_of(" \t\r\n");
  type = begin == std::string::npos ? std::string() : type.substr(begin, end - begin + 1);
  const bool classic =
      type.empty() || type == "text/javascript" ||
      type == "application/javascript" || type == "text/ecmascript" ||
      type == "application/ecmascript" || type == "text/jscript";
  v8::Local<v8::Context> ctx = context();
  if (!classic) {
    v8::Local<v8::Object> event = MakeEvent(ctx, "load", false, false, true);
    Dispatch(script, event, true);
    return;
  }

  bool ok = true;
  std::string source;
  std::string name = "inline";
  const std::string src = Attr(script, "src");
  if (!src.empty()) {
    const std::string resolved = ResolveUrl(doc_->url, src);
    auto it = resources_.find(resolved);
    if (it == resources_.end()) it = resources_.find(src);
    if (it != resources_.end()) {
      source = it->second;
      name = resolved;
    } else {
      NetRequest request;
      request.method = "GET";
      request.url = resolved;
      const std::string cookie = env_->CookieHeader(resolved);
      if (!cookie.empty()) request.headers["Cookie"] = cookie;
      NetResponse response = env_->net->Fetch(
          request, env_->profile.String("navigator.userAgent"),
          env_->profile.String("navigator.language"));
      if (!response.error.empty() || response.status < 200 ||
          response.status >= 300) {
        ok = false;
      } else {
        source = response.body;
        name = resolved;
        for (const auto& header : response.header_lines) {
          if (Lower(header.first) == "set-cookie") {
            env_->SetCookie(
                header.second,
                response.url.empty() ? resolved : response.url);
          }
        }
      }
    }
  } else {
    source = script->TextContent();
  }

  if (ok && !source.empty()) RunScript(source, name, script);
  v8::Local<v8::Object> event =
      MakeEvent(ctx, ok ? "load" : "error", false, false, true);
  Dispatch(script, event, true);
}

void DomRuntime::ScheduleDynamicScripts(DomNode* root) {
  if (!root || !env_ || !env_->real_network || suppress_scripts_ || !doc_) {
    return;
  }
  std::vector<DomNode*> scripts;
  std::function<void(DomNode*)> collect = [&](DomNode* node) {
    if (!node) return;
    if (node->type == DomNodeType::kElement && node->tag == "script" &&
        !node->script_started && IsNodeConnected(node)) {
      scripts.push_back(node);
    }
    for (const auto& child : node->children) collect(child.get());
  };
  collect(root);
  for (DomNode* script : scripts) {
    if (script->script_started) continue;
    if (std::find(pending_dynamic_scripts_.begin(),
                  pending_dynamic_scripts_.end(),
                  script) != pending_dynamic_scripts_.end()) {
      continue;
    }
    if (script_run_depth_ > 0 || flushing_dynamic_scripts_) {
      pending_dynamic_scripts_.push_back(script);
    } else {
      ExecuteDynamicScriptNow(script);
    }
  }
}

void DomRuntime::FlushPendingDynamicScripts() {
  if (flushing_dynamic_scripts_) return;
  flushing_dynamic_scripts_ = true;
  while (!pending_dynamic_scripts_.empty()) {
    DomNode* script = pending_dynamic_scripts_.front();
    pending_dynamic_scripts_.erase(pending_dynamic_scripts_.begin());
    if (!script || script->script_started || !IsNodeConnected(script)) {
      continue;
    }
    ExecuteDynamicScriptNow(script);
  }
  flushing_dynamic_scripts_ = false;
}

void DomRuntime::ExecuteScript(DomNode* script) {
  if (suppress_scripts_) return;
  if (!script || script->script_started) return;
  script->script_started = true;
  std::string source;
  std::string name = "inline";
  const std::string src = Attr(script, "src");
  if (!src.empty()) {
    const std::string resolved = ResolveUrl(doc_->url, src);
    auto it = resources_.find(resolved);
    if (it == resources_.end()) it = resources_.find(src);
    if (it != resources_.end()) {
      source = it->second;
      name = resolved;
    } else if (env_ && env_->real_network && env_->net) {
      NetRequest request;
      request.method = "GET";
      request.url = resolved;
      const std::string cookie = env_->CookieHeader(resolved);
      if (!cookie.empty()) request.headers["Cookie"] = cookie;
      NetResponse response =
          env_->net->Fetch(request, env_->profile.String("navigator.userAgent"),
                           env_->profile.String("navigator.language"));
      if (!response.ok() || response.body.empty()) return;
      source = response.body;
      name = resolved;
      for (const auto& header : response.header_lines) {
        if (Lower(header.first) == "set-cookie") {
          env_->SetCookie(header.second,
                          response.url.empty() ? resolved : response.url);
        }
      }
    } else {
      return;
    }
  } else {
    source = script->TextContent();
  }
  if (source.empty()) return;
  RunScript(source, name, script);
}

void DomRuntime::RunScript(const std::string& source, const std::string& name,
                           DomNode* script_node) {
  if (suppress_scripts_) return;
  v8::Local<v8::Context> ctx = context();
  v8::Context::Scope context_scope(ctx);
  if (!all_synced_) SyncAllCollection();
  if (TraceDomEnabled()) {
    const std::string line =
        "[dom] run \"" + name + "\" (" + std::to_string(source.size()) + ")\n";
    std::fprintf(stderr, "%s", line.c_str());
    std::fflush(stderr);
  }
  ++script_run_depth_;
  auto run_body = [&]() {
    v8::TryCatch try_catch(iso_);
    v8::Local<v8::String> source_string;
    if (!v8::String::NewFromUtf8(iso_, source.data(), v8::NewStringType::kNormal,
                                 static_cast<int>(source.size()))
             .ToLocal(&source_string)) {
      return;
    }
    v8::Local<v8::Value> resource_name;
    if (!v8::String::NewFromUtf8(iso_, name.data(), v8::NewStringType::kNormal,
                                 static_cast<int>(name.size()))
             .ToLocal(&resource_name)) {
      return;
    }
    auto record_error = [&]() {
      if (!try_catch.HasCaught()) return;
      v8::String::Utf8Value text(iso_, try_catch.Exception());
      env_->last_script_error = *text ? *text : std::string();
      if (TraceDomEnabled()) {
        std::string line = "[dom] error in " + name + ": " +
                           env_->last_script_error + "\n";
        std::fprintf(stderr, "%s", line.c_str());
        std::fflush(stderr);
      }
      v8::Local<v8::Object> tool =
          GetToolData(iso_, ctx, env_->tool_namespace);
      if (!tool.IsEmpty()) {
        Set(ctx, tool, "lastError", V8Str(iso_, env_->last_script_error));
      }
    };
    v8::ScriptOrigin origin(resource_name);
    v8::Local<v8::Script> script;
    if (!v8::Script::Compile(ctx, source_string, &origin).ToLocal(&script)) {
      record_error();
      return;
    }
    DomNode* previous = doc_->current_script;
    doc_->current_script = script_node;
    v8::Local<v8::Value> result;
    if (!script->Run(ctx).ToLocal(&result)) record_error();
    doc_->current_script = previous;
  };
  run_body();
  --script_run_depth_;
  if (script_run_depth_ == 0) FlushPendingDynamicScripts();
}

DomNode* DomRuntime::FindById(DomNode* root, const std::string& id) {
  for (const auto& child : root->children) {
    if (child->type == DomNodeType::kElement &&
        Attr(child.get(), "id") == id) {
      return child.get();
    }
    if (DomNode* found = FindById(child.get(), id)) return found;
  }
  return nullptr;
}

DomNode* DomRuntime::QuerySelector(DomNode* root, const std::string& selector,
                                   bool first,
                                   std::vector<DomNode*>* out) {
  std::vector<DomNode*> all;
  CollectElements(root, &all);
  for (DomNode* node : all) {
    if (!Matches(node, selector)) continue;
    out->push_back(node);
    if (first) break;
  }
  if (out->empty()) {
    // Rui-shu style VMs remove their <meta>/<script> nodes after execution but
    // later inline scripts may still query them. Fall back to detached nodes.
    for (const auto& orphan : orphans_) {
      std::vector<DomNode*> detached;
      CollectElements(orphan.get(), &detached);
      for (DomNode* node : detached) {
        if (!Matches(node, selector)) continue;
        out->push_back(node);
        if (first) break;
      }
      if (first && !out->empty()) break;
    }
  }
  return out->empty() ? nullptr : out->front();
}

