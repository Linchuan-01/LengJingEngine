// Included by dom.cc: DOM wrappers, accessors and methods.

#include "src/graphics/graphics.h"

namespace {

std::string Upper(std::string value) {
  for (char& c : value) c = static_cast<char>(std::toupper(c));
  return value;
}

void NodeTypeGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  int type = 0;
  if (node) {
    switch (node->type) {
      case DomNodeType::kElement: type = 1; break;
      case DomNodeType::kText: type = 3; break;
      case DomNodeType::kComment: type = 8; break;
      case DomNodeType::kDocument: type = 9; break;
      case DomNodeType::kFragment: type = 11; break;
    }
  }
  info.GetReturnValue().Set(v8::Integer::New(info.GetIsolate(), type));
}

std::string NodeName(const DomNode* node) {
  if (!node) return "";
  switch (node->type) {
    case DomNodeType::kDocument: return "#document";
    case DomNodeType::kFragment: return "#document-fragment";
    case DomNodeType::kText: return "#text";
    case DomNodeType::kComment: return "#comment";
    case DomNodeType::kElement: return Upper(node->tag);
  }
  return "";
}

void NodeNameGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(
      V8Str(info.GetIsolate(), NodeName(ThisNode(info))));
}

void NodeValueGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  if (node && (node->type == DomNodeType::kText ||
               node->type == DomNodeType::kComment)) {
    info.GetReturnValue().Set(V8Str(iso, node->data));
  } else {
    info.GetReturnValue().Set(v8::Null(iso));
  }
}

void NodeValueSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (node && info.Length() >= 1) node->data = Utf8(info.GetIsolate(), info[0]);
}

void DataLengthGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  info.GetReturnValue().Set(v8::Integer::New(
      info.GetIsolate(), node ? static_cast<int>(node->data.size()) : 0));
}

void TextContentGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  info.GetReturnValue().Set(V8Str(iso, node ? node->TextContent() : ""));
}

void TextContentSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (node && info.Length() >= 1) {
    node->SetTextContent(Utf8(info.GetIsolate(), info[0]));
  }
}

void ParentNodeGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  if (!node || !node->parent || node->parent->type == DomNodeType::kDocument) {
    info.GetReturnValue().Set(v8::Null(iso));
  } else {
    info.GetReturnValue().Set(node->runtime->Wrap(node->parent));
  }
}

void ParentElementGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  if (!node || !node->parent || node->parent->type != DomNodeType::kElement) {
    info.GetReturnValue().Set(v8::Null(iso));
  } else {
    info.GetReturnValue().Set(node->runtime->Wrap(node->parent));
  }
}

v8::Local<v8::Object> MakeCollection(v8::Local<v8::Context> ctx,
                                     DomRuntime* runtime,
                                     const std::vector<DomNode*>& list,
                                     const char* tag) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> collection = v8::Object::New(iso);
  if (runtime) {
    auto it = runtime->html_protos_.find(tag);
    if (it != runtime->html_protos_.end() && !it->second.IsEmpty()) {
      collection->SetPrototype(ctx, it->second.Get(iso)).Check();
    }
  }
  for (size_t i = 0; i < list.size(); ++i) {
    collection
        ->Set(ctx, static_cast<uint32_t>(i), list[i]->runtime->Wrap(list[i]))
        .Check();
  }
  collection
      ->DefineOwnProperty(ctx, S(iso, "length"),
                          v8::Integer::New(iso, static_cast<int>(list.size())),
                          v8::PropertyAttribute::DontEnum)
      .Check();
  return collection;
}

v8::Local<v8::Object> ChildrenArray(v8::Local<v8::Context> ctx, DomNode* node,
                                   bool elements_only) {
  std::vector<DomNode*> list;
  if (node) {
    for (const auto& child : node->children) {
      if (elements_only && child->type != DomNodeType::kElement) continue;
      list.push_back(child.get());
    }
  }
  return MakeCollection(ctx, node ? node->runtime : nullptr, list,
                        elements_only ? "HTMLCollection" : "NodeList");
}

void CollectionItem(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Value> value;
  if (info.Length() >= 1 &&
      info.This()
          ->Get(ctx, static_cast<uint32_t>(
                         info[0]->Int32Value(ctx).FromMaybe(0)))
          .ToLocal(&value) &&
      !value->IsUndefined()) {
    info.GetReturnValue().Set(value);
  } else {
    info.GetReturnValue().Set(v8::Null(iso));
  }
}

void CollectionNamedItem(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 1) {
    info.GetReturnValue().Set(v8::Null(iso));
    return;
  }
  const std::string name = Utf8(iso, info[0]);
  v8::Local<v8::Value> length_value;
  if (!info.This()->Get(ctx, S(iso, "length")).ToLocal(&length_value)) return;
  const int length = static_cast<int>(length_value->Int32Value(ctx).FromMaybe(0));
  for (int i = 0; i < length; ++i) {
    v8::Local<v8::Value> item;
    if (!info.This()->Get(ctx, static_cast<uint32_t>(i)).ToLocal(&item) ||
        !item->IsObject()) {
      continue;
    }
    v8::Local<v8::Object> obj = item.As<v8::Object>();
    v8::Local<v8::Value> id_value;
    if (obj->Get(ctx, S(iso, "id")).ToLocal(&id_value) &&
        Utf8(iso, id_value) == name) {
      info.GetReturnValue().Set(item);
      return;
    }
    v8::Local<v8::Value> name_value;
    if (obj->Get(ctx, S(iso, "name")).ToLocal(&name_value) &&
        Utf8(iso, name_value) == name) {
      info.GetReturnValue().Set(item);
      return;
    }
  }
  info.GetReturnValue().Set(v8::Null(iso));
}

void ChildNodesGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(ChildrenArray(
      info.GetIsolate()->GetCurrentContext(), ThisNode(info), false));
}

void ChildrenGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(ChildrenArray(
      info.GetIsolate()->GetCurrentContext(), ThisNode(info), true));
}

void FirstChildGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  if (node && !node->children.empty()) {
    info.GetReturnValue().Set(
        node->runtime->Wrap(node->children.front().get()));
  } else {
    info.GetReturnValue().Set(v8::Null(iso));
  }
}

void LastChildGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  if (node && !node->children.empty()) {
    info.GetReturnValue().Set(
        node->runtime->Wrap(node->children.back().get()));
  } else {
    info.GetReturnValue().Set(v8::Null(iso));
  }
}

void FirstElementChildGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  if (node) {
    for (const auto& child : node->children) {
      if (child->type == DomNodeType::kElement) {
        info.GetReturnValue().Set(child->runtime->Wrap(child.get()));
        return;
      }
    }
  }
  info.GetReturnValue().Set(v8::Null(iso));
}

void LastElementChildGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  if (node) {
    for (auto it = node->children.rbegin(); it != node->children.rend(); ++it) {
      if ((*it)->type == DomNodeType::kElement) {
        info.GetReturnValue().Set((*it)->runtime->Wrap(it->get()));
        return;
      }
    }
  }
  info.GetReturnValue().Set(v8::Null(iso));
}

void NextElementSiblingGetter(
    const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* next = NextElementSibling(ThisNode(info));
  if (next) {
    info.GetReturnValue().Set(next->runtime->Wrap(next));
  } else {
    info.GetReturnValue().Set(v8::Null(iso));
  }
}

void PreviousElementSiblingGetter(
    const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* prev = PreviousElementSibling(ThisNode(info));
  if (prev) {
    info.GetReturnValue().Set(prev->runtime->Wrap(prev));
  } else {
    info.GetReturnValue().Set(v8::Null(iso));
  }
}

void ChildElementCountGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  int count = 0;
  if (node) {
    for (const auto& child : node->children) {
      if (child->type == DomNodeType::kElement) ++count;
    }
  }
  info.GetReturnValue().Set(v8::Integer::New(info.GetIsolate(), count));
}

void OwnerDocumentGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (node && node->runtime) {
    info.GetReturnValue().Set(node->runtime->document_object());
  } else {
    info.GetReturnValue().Set(v8::Null(info.GetIsolate()));
  }
}

void IsConnectedGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  bool connected = false;
  for (DomNode* n = node; n; n = n->parent) {
    if (n->type == DomNodeType::kDocument) {
      connected = true;
      break;
    }
  }
  info.GetReturnValue().Set(v8::Boolean::New(info.GetIsolate(), connected));
}

void TagNameGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  info.GetReturnValue().Set(
      V8Str(info.GetIsolate(), node ? Upper(node->tag) : ""));
}

void IdGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(
      V8Str(info.GetIsolate(), Attr(ThisNode(info), "id")));
}

void IdSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (node && info.Length() >= 1) {
    node->attrs["id"] = Utf8(info.GetIsolate(), info[0]);
  }
}

void ClassNameGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(
      V8Str(info.GetIsolate(), Attr(ThisNode(info), "class")));
}

void ClassNameSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (node && info.Length() >= 1) {
    node->attrs["class"] = Utf8(info.GetIsolate(), info[0]);
  }
}

void InnerHtmlGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  info.GetReturnValue().Set(
      V8Str(info.GetIsolate(), node ? node->InnerHtml() : ""));
}

void InnerHtmlSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (!node || !node->runtime || info.Length() < 1) return;
  if (node == node->runtime->document()->html) {
    DomDocument* doc = node->runtime->document();
    for (auto it = node->children.begin(); it != node->children.end();) {
      if ((*it)->tag == "head" || (*it)->tag == "body") {
        auto holder = std::move(*it);
        it = node->children.erase(it);
        node->runtime->orphans_.push_back(std::move(holder));
      } else {
        ++it;
      }
    }
    doc->head = nullptr;
    doc->body = nullptr;
  }
  node->SetInnerHtml(Utf8(info.GetIsolate(), info[0]));
  if (node == node->runtime->document()->html) {
    node->runtime->RefreshDocumentPointers();
  }
}

void OuterHtmlGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  info.GetReturnValue().Set(
      V8Str(info.GetIsolate(), node ? node->OuterHtml() : ""));
}

void ValueGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(
      V8Str(info.GetIsolate(), Attr(ThisNode(info), "value")));
}

void ValueSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (node && info.Length() >= 1) {
    node->attrs["value"] = Utf8(info.GetIsolate(), info[0]);
  }
}

void CheckedGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  info.GetReturnValue().Set(v8::Boolean::New(
      info.GetIsolate(), node && Attr(node, "checked") == "true"));
}

void CheckedSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (!node || info.Length() < 1) return;
  if (info[0]->BooleanValue(info.GetIsolate())) {
    node->attrs["checked"] = "true";
  } else {
    node->attrs.erase("checked");
  }
}

struct AnchorParts {
  std::string href;
  std::string origin;
  std::string protocol;
  std::string host;
  std::string hostname;
  std::string port;
  std::string pathname;
  std::string search;
  std::string hash;
};

AnchorParts ParseAnchor(const std::string& url) {
  AnchorParts p;
  p.href = url;
  const size_t scheme_end = url.find("://");
  if (scheme_end == std::string::npos) {
    p.pathname = url.empty() ? "/" : url;
    return p;
  }
  p.protocol = url.substr(0, scheme_end + 1);
  const size_t auth_start = scheme_end + 3;
  size_t path_start = url.find_first_of("/?#", auth_start);
  const std::string authority =
      url.substr(auth_start, path_start == std::string::npos
                                 ? std::string::npos
                                 : path_start - auth_start);
  std::string host_port = authority;
  const size_t at = host_port.rfind('@');
  if (at != std::string::npos) host_port = host_port.substr(at + 1);
  const size_t colon = host_port.rfind(':');
  if (colon != std::string::npos && host_port.find(']') == std::string::npos) {
    p.hostname = host_port.substr(0, colon);
    p.port = host_port.substr(colon + 1);
  } else {
    p.hostname = host_port;
  }
  p.host = p.port.empty() ? p.hostname : p.hostname + ":" + p.port;
  p.origin = p.protocol + "//" + p.host;
  const std::string rest =
      path_start == std::string::npos ? "" : url.substr(path_start);
  const size_t q = rest.find('?');
  const size_t h = rest.find('#');
  const size_t path_end =
      std::min(q == std::string::npos ? rest.size() : q,
               h == std::string::npos ? rest.size() : h);
  p.pathname = rest.substr(0, path_end);
  if (p.pathname.empty()) p.pathname = "/";
  if (q != std::string::npos) {
    const size_t hend = h == std::string::npos ? rest.size() : h;
    p.search = rest.substr(q, hend - q);
  }
  if (h != std::string::npos) p.hash = rest.substr(h);
  return p;
}

std::string AnchorHref(DomNode* node) {
  if (!node || !node->runtime || !node->runtime->document()) return "";
  return node->runtime->ResolveUrl(node->runtime->document()->url,
                                   Attr(node, "href"));
}

void HrefGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(
      V8Str(info.GetIsolate(), Attr(ThisNode(info), "href")));
}

[[maybe_unused]] void AnchorPartGetter(
    const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  const AnchorParts parts = ParseAnchor(AnchorHref(node));
  const std::string part = Utf8(iso, info.Data());
  const std::string* value = &parts.href;
  if (part == "origin") value = &parts.origin;
  else if (part == "protocol") value = &parts.protocol;
  else if (part == "host") value = &parts.host;
  else if (part == "hostname") value = &parts.hostname;
  else if (part == "port") value = &parts.port;
  else if (part == "pathname") value = &parts.pathname;
  else if (part == "search") value = &parts.search;
  else if (part == "hash") value = &parts.hash;
  info.GetReturnValue().Set(V8Str(iso, *value));
}

void HrefSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (node && info.Length() >= 1) {
    node->attrs["href"] = Utf8(info.GetIsolate(), info[0]);
  }
}

void SrcGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(
      V8Str(info.GetIsolate(), Attr(ThisNode(info), "src")));
}

void SrcSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (node && info.Length() >= 1) {
    node->attrs["src"] = Utf8(info.GetIsolate(), info[0]);
  }
}

void ZeroGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(v8::Integer::New(info.GetIsolate(), 0));
}

void EmptyRectGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> rect = v8::Object::New(iso);
  for (const char* key :
       {"x", "y", "width", "height", "top", "left", "right", "bottom"}) {
    Set(ctx, rect, key, v8::Number::New(iso, 0.0));
  }
  info.GetReturnValue().Set(rect);
}

void EmptyArrayGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(v8::Array::New(info.GetIsolate(), 0));
}

void GetAttribute(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  if (!node || info.Length() < 1) {
    info.GetReturnValue().Set(v8::Null(iso));
    return;
  }
  auto it = node->attrs.find(Lower(Utf8(iso, info[0])));
  if (it == node->attrs.end()) {
    info.GetReturnValue().Set(v8::Null(iso));
  } else {
    info.GetReturnValue().Set(V8Str(iso, it->second));
  }
}

void SetAttribute(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (node && info.Length() >= 2) {
    node->attrs[Lower(Utf8(info.GetIsolate(), info[0]))] =
        Utf8(info.GetIsolate(), info[1]);
  }
}

void RemoveAttribute(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (node && info.Length() >= 1) {
    node->attrs.erase(Lower(Utf8(info.GetIsolate(), info[0])));
  }
}

void HasAttribute(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  bool has = false;
  if (node && info.Length() >= 1) {
    has = node->attrs.count(Lower(Utf8(info.GetIsolate(), info[0]))) > 0;
  }
  info.GetReturnValue().Set(v8::Boolean::New(info.GetIsolate(), has));
}

void GetAttributeNames(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  DomNode* node = ThisNode(info);
  v8::Local<v8::Array> out =
      v8::Array::New(iso, node ? static_cast<int>(node->attrs.size()) : 0);
  if (node) {
    int i = 0;
    for (const auto& kv : node->attrs) {
      out->Set(ctx, static_cast<uint32_t>(i++), V8Str(iso, kv.first)).Check();
    }
  }
  info.GetReturnValue().Set(out);
}

void QuerySelectorFn(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  if (!node || info.Length() < 1) {
    info.GetReturnValue().Set(v8::Null(iso));
    return;
  }
  std::vector<DomNode*> out;
  node->runtime->QuerySelector(node, Utf8(iso, info[0]), true, &out);
  if (out.empty()) {
    info.GetReturnValue().Set(v8::Null(iso));
  } else {
    info.GetReturnValue().Set(out.front()->runtime->Wrap(out.front()));
  }
}

void QuerySelectorAllFn(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  DomNode* node = ThisNode(info);
  std::vector<DomNode*> out;
  if (node && info.Length() >= 1) {
    node->runtime->QuerySelector(node, Utf8(iso, info[0]), false, &out);
  }
  info.GetReturnValue().Set(
      MakeCollection(ctx, node ? node->runtime : nullptr, out, "NodeList"));
}

void GetElementsByTagName(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  DomNode* node = ThisNode(info);
  std::vector<DomNode*> all;
  if (node) CollectElements(node, &all);
  std::vector<DomNode*> out;
  if (node && info.Length() >= 1) {
    const std::string tag = Lower(Utf8(iso, info[0]));
    for (DomNode* n : all) {
      if (tag == "*" || n->tag == tag) out.push_back(n);
    }
    if (out.empty()) {
      for (const auto& orphan : node->runtime->orphans_) {
        std::vector<DomNode*> detached;
        CollectElements(orphan.get(), &detached);
        for (DomNode* n : detached) {
          if (tag == "*" || n->tag == tag) out.push_back(n);
        }
        if (!out.empty()) break;
      }
    }
  }
  info.GetReturnValue().Set(
      MakeCollection(ctx, node ? node->runtime : nullptr, out, "HTMLCollection"));
}

void GetElementsByClassName(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  DomNode* node = ThisNode(info);
  std::vector<DomNode*> all;
  if (node) CollectElements(node, &all);
  std::vector<DomNode*> out;
  if (node && info.Length() >= 1) {
    const std::string cls = Utf8(iso, info[0]);
    for (DomNode* n : all) {
      if (HasClass(Attr(n, "class"), cls)) out.push_back(n);
    }
  }
  info.GetReturnValue().Set(
      MakeCollection(ctx, node ? node->runtime : nullptr, out, "HTMLCollection"));
}

void MatchesFn(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  const bool ok = node && info.Length() >= 1 &&
                  Matches(node, Utf8(info.GetIsolate(), info[0]));
  info.GetReturnValue().Set(v8::Boolean::New(info.GetIsolate(), ok));
}

void Closest(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  if (!node || info.Length() < 1) {
    info.GetReturnValue().Set(v8::Null(iso));
    return;
  }
  const std::string selector = Utf8(iso, info[0]);
  for (DomNode* n = node; n; n = n->parent) {
    if (n->type == DomNodeType::kElement && Matches(n, selector)) {
      info.GetReturnValue().Set(n->runtime->Wrap(n));
      return;
    }
  }
  info.GetReturnValue().Set(v8::Null(iso));
}

void InsertAdjacentHtml(const v8::FunctionCallbackInfo<v8::Value>& info) {}

void Focus(const v8::FunctionCallbackInfo<v8::Value>& info) {}
void Blur(const v8::FunctionCallbackInfo<v8::Value>& info) {}

void Click(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (node && node->runtime) node->runtime->DispatchClick(node);
}

void ClassListAdd(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (!node) return;
  auto classes = SplitClass(Attr(node, "class"));
  for (int i = 0; i < info.Length(); ++i) {
    const std::string name = Utf8(info.GetIsolate(), info[i]);
    if (name.empty()) continue;
    bool exists = false;
    for (const auto& c : classes) exists = exists || c == name;
    if (!exists) classes.push_back(name);
  }
  node->attrs["class"] = JoinClass(classes);
}

void ClassListRemove(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (!node) return;
  auto classes = SplitClass(Attr(node, "class"));
  for (int i = 0; i < info.Length(); ++i) {
    const std::string name = Utf8(info.GetIsolate(), info[i]);
    classes.erase(std::remove(classes.begin(), classes.end(), name),
                  classes.end());
  }
  node->attrs["class"] = JoinClass(classes);
}

void ClassListContains(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  bool contains = false;
  if (node && info.Length() >= 1) {
    contains = HasClass(Attr(node, "class"), Utf8(info.GetIsolate(), info[0]));
  }
  info.GetReturnValue().Set(v8::Boolean::New(info.GetIsolate(), contains));
}

void ClassListToggle(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (!node || info.Length() < 1) return;
  const std::string name = Utf8(info.GetIsolate(), info[0]);
  auto classes = SplitClass(Attr(node, "class"));
  auto it = std::find(classes.begin(), classes.end(), name);
  const bool present = it != classes.end();
  if (present) classes.erase(it); else classes.push_back(name);
  node->attrs["class"] = JoinClass(classes);
  info.GetReturnValue().Set(v8::Boolean::New(info.GetIsolate(), !present));
}

void ClassListValueGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(
      V8Str(info.GetIsolate(), Attr(ThisNode(info), "class")));
}

void ClassListLengthGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  info.GetReturnValue().Set(v8::Integer::New(
      info.GetIsolate(),
      node ? static_cast<int>(SplitClass(Attr(node, "class")).size()) : 0));
}

void StyleCssTextGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  info.GetReturnValue().Set(
      V8Str(info.GetIsolate(), node ? node->style : ""));
}

void StyleCssTextSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (!node || info.Length() < 1) return;
  node->style = Utf8(info.GetIsolate(), info[0]);
  node->attrs["style"] = node->style;
}

std::string StyleGet(const std::string& css, const std::string& name) {
  const std::string lower_name = Lower(name);
  size_t pos = 0;
  while (pos < css.size()) {
    size_t semi = css.find(';', pos);
    if (semi == std::string::npos) semi = css.size();
    const std::string decl = Trim(css.substr(pos, semi - pos));
    const size_t colon = decl.find(':');
    if (colon != std::string::npos &&
        Lower(Trim(decl.substr(0, colon))) == lower_name) {
      return Trim(decl.substr(colon + 1));
    }
    pos = semi + 1;
  }
  return std::string();
}

void StyleGetProperty(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  std::string value;
  if (node && info.Length() >= 1) {
    value = StyleGet(node->style, Utf8(info.GetIsolate(), info[0]));
  }
  info.GetReturnValue().Set(V8Str(info.GetIsolate(), value));
}

void StyleSetProperty(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (!node || info.Length() < 2) return;
  node->style += Utf8(info.GetIsolate(), info[0]) + ":" +
                 Utf8(info.GetIsolate(), info[1]) + ";";
  node->attrs["style"] = node->style;
}

void StyleRemoveProperty(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (!node || info.Length() < 1) return;
  const std::string name = Lower(Utf8(info.GetIsolate(), info[0]));
  std::string out;
  size_t pos = 0;
  while (pos < node->style.size()) {
    size_t semi = node->style.find(';', pos);
    if (semi == std::string::npos) semi = node->style.size();
    const std::string decl = Trim(node->style.substr(pos, semi - pos));
    const size_t colon = decl.find(':');
    if (colon == std::string::npos ||
        Lower(Trim(decl.substr(0, colon))) != name) {
      out += decl + ";";
    }
    pos = semi + 1;
  }
  node->style = out;
  node->attrs["style"] = out;
}

void DocumentElementGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  if (!node || !node->runtime || !node->runtime->document()->html) {
    info.GetReturnValue().Set(v8::Null(iso));
    return;
  }
  DomNode* html = node->runtime->document()->html;
  info.GetReturnValue().Set(html->runtime->Wrap(html));
}

void DocumentHeadGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  if (!node || !node->runtime || !node->runtime->document()->head) {
    info.GetReturnValue().Set(v8::Null(iso));
    return;
  }
  DomNode* head = node->runtime->document()->head;
  info.GetReturnValue().Set(head->runtime->Wrap(head));
}

void DocumentBodyGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  if (!node || !node->runtime || !node->runtime->document()->body) {
    info.GetReturnValue().Set(v8::Null(iso));
    return;
  }
  DomNode* body = node->runtime->document()->body;
  info.GetReturnValue().Set(body->runtime->Wrap(body));
}

void DocumentTitleGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  std::string title;
  if (node && node->runtime) {
    std::vector<DomNode*> all;
    CollectElements(&node->runtime->document()->root, &all);
    for (DomNode* n : all) {
      if (n->tag == "title") {
        title = n->TextContent();
        break;
      }
    }
  }
  info.GetReturnValue().Set(V8Str(info.GetIsolate(), title));
}

void DocumentTitleSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (!node || !node->runtime || info.Length() < 1) return;
  DomDocument* doc = node->runtime->document();
  DomNode* title = nullptr;
  if (doc->head) {
    for (const auto& child : doc->head->children) {
      if (child->tag == "title") {
        title = child.get();
        break;
      }
    }
  }
  if (!title && doc->head) {
    auto value = std::make_unique<DomNode>();
    value->type = DomNodeType::kElement;
    value->tag = "title";
    value->runtime = node->runtime;
    title = doc->head->Append(std::move(value));
  }
  if (title) title->SetTextContent(Utf8(info.GetIsolate(), info[0]));
}

void DocumentUrlGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  info.GetReturnValue().Set(V8Str(
      info.GetIsolate(),
      node && node->runtime ? node->runtime->document()->url : ""));
}

void DocumentReadyStateGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  info.GetReturnValue().Set(V8Str(
      info.GetIsolate(),
      node && node->runtime ? node->runtime->document()->ready_state
                            : "complete"));
}

void DocumentCompatModeGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(
      V8Str(info.GetIsolate(), "CSS1Compat"));
}

void DocumentCookieGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  info.GetReturnValue().Set(V8Str(iso, env ? env->DocumentCookie() : ""));
}

void DocumentCookieSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  DomNode* node = ThisNode(info);
  if (env && node && node->runtime && info.Length() >= 1) {
    env->SetCookie(Utf8(iso, info[0]), node->runtime->document()->url);
  }
}

void CurrentScriptGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  DomNode* script = node && node->runtime
                        ? node->runtime->document()->current_script
                        : nullptr;
  if (script) {
    info.GetReturnValue().Set(script->runtime->Wrap(script));
  } else {
    info.GetReturnValue().Set(v8::Null(iso));
  }
}

void ScriptsGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  DomNode* node = ThisNode(info);
  std::vector<DomNode*> all;
  std::vector<DomNode*> scripts;
  if (node && node->runtime) {
    CollectElements(&node->runtime->document()->root, &all);
  }
  for (DomNode* n : all) {
    if (n->tag == "script") scripts.push_back(n);
  }
  if (node && node->runtime) {
    for (const auto& orphan : node->runtime->orphans_) {
      std::vector<DomNode*> detached;
      CollectElements(orphan.get(), &detached);
      for (DomNode* n : detached) {
        if (n->tag == "script") scripts.push_back(n);
      }
    }
  }
  info.GetReturnValue().Set(MakeCollection(
      ctx, node ? node->runtime : nullptr, scripts, "HTMLCollection"));
}

void CreateElement(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* doc = ThisNode(info);
  if (!doc || !doc->runtime || info.Length() < 1) {
    info.GetReturnValue().Set(v8::Null(iso));
    return;
  }
  auto node = std::make_unique<DomNode>();
  node->type = DomNodeType::kElement;
  node->runtime = doc->runtime;
  node->tag = Lower(Utf8(iso, info[0]));
  DomNode* raw = doc->runtime->AdoptNode(std::move(node));
  info.GetReturnValue().Set(raw->runtime->Wrap(raw));
}

void CreateTextNode(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* doc = ThisNode(info);
  if (!doc || !doc->runtime) {
    info.GetReturnValue().Set(v8::Null(iso));
    return;
  }
  auto node = std::make_unique<DomNode>();
  node->type = DomNodeType::kText;
  node->runtime = doc->runtime;
  node->data = info.Length() >= 1 ? Utf8(iso, info[0]) : "";
  DomNode* raw = doc->runtime->AdoptNode(std::move(node));
  info.GetReturnValue().Set(raw->runtime->Wrap(raw));
}

void CreateComment(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* doc = ThisNode(info);
  if (!doc || !doc->runtime) {
    info.GetReturnValue().Set(v8::Null(iso));
    return;
  }
  auto node = std::make_unique<DomNode>();
  node->type = DomNodeType::kComment;
  node->runtime = doc->runtime;
  node->data = info.Length() >= 1 ? Utf8(iso, info[0]) : "";
  DomNode* raw = doc->runtime->AdoptNode(std::move(node));
  info.GetReturnValue().Set(raw->runtime->Wrap(raw));
}

void CreateDocumentFragment(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* doc = ThisNode(info);
  if (!doc || !doc->runtime) {
    info.GetReturnValue().Set(v8::Null(iso));
    return;
  }
  auto node = std::make_unique<DomNode>();
  node->type = DomNodeType::kFragment;
  node->runtime = doc->runtime;
  DomNode* raw = doc->runtime->AdoptNode(std::move(node));
  info.GetReturnValue().Set(raw->runtime->Wrap(raw));
}

void GetElementById(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  if (!node || !node->runtime || info.Length() < 1) {
    info.GetReturnValue().Set(v8::Null(iso));
    return;
  }
  const std::string id = Utf8(iso, info[0]);
  DomNode* found =
      node->runtime->FindById(&node->runtime->document()->root, id);
  if (!found) {
    for (const auto& orphan : node->runtime->orphans_) {
      found = node->runtime->FindById(orphan.get(), id);
      if (found) break;
    }
  }
  if (found) {
    info.GetReturnValue().Set(found->runtime->Wrap(found));
  } else {
    info.GetReturnValue().Set(v8::Null(iso));
  }
}

void DocumentWrite(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  if (!node || !node->runtime) return;
  DomNode* body = node->runtime->document()->body;
  if (!body) return;
  std::string text;
  for (int i = 0; i < info.Length(); ++i) {
    if (info[i]->IsString()) text += Utf8(iso, info[i]);
  }
  node->runtime->ParseInto(body, text, true);
}

void DocumentOpen(const v8::FunctionCallbackInfo<v8::Value>& info) {}
void DocumentClose(const v8::FunctionCallbackInfo<v8::Value>& info) {}

void CreateEvent(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom) return;
  info.GetReturnValue().Set(env->dom->MakeEvent(ctx, "", false, false, false));
}

}  // namespace

v8::Local<v8::Object> DomRuntime::document_object() const {
  return document_.Get(iso_);
}

DomNode* DomRuntime::Unwrap(v8::Local<v8::Value> value) {
  if (!value->IsObject()) return nullptr;
  v8::Local<v8::Context> ctx = context();
  v8::Local<v8::Value> node;
  if (!value.As<v8::Object>()->GetPrivate(ctx, NodeKey(iso_)).ToLocal(&node) ||
      !node->IsExternal()) {
    return nullptr;
  }
  return static_cast<DomNode*>(
      node.As<v8::External>()->Value(v8::kExternalPointerTypeTagDefault));
}

void DomRuntime::RetireChildren(
    std::vector<std::unique_ptr<DomNode>>* children) {
  for (auto& child : *children) {
    child->parent = nullptr;
    if (child->SubtreeHasWrapper()) {
      retired_.push_back(std::move(child));
    }
  }
  children->clear();
}

std::unique_ptr<DomNode> DomRuntime::DetachNode(DomNode* node) {
  if (!node) return nullptr;
  if (node->parent) {
    auto& list = node->parent->children;
    for (auto it = list.begin(); it != list.end(); ++it) {
      if (it->get() == node) {
        auto holder = std::move(*it);
        list.erase(it);
        holder->parent = nullptr;
        return holder;
      }
    }
  }
  for (auto it = orphans_.begin(); it != orphans_.end(); ++it) {
    if (it->get() == node) {
      auto holder = std::move(*it);
      orphans_.erase(it);
      return holder;
    }
  }
  for (auto it = retired_.begin(); it != retired_.end(); ++it) {
    if (it->get() == node) {
      auto holder = std::move(*it);
      retired_.erase(it);
      return holder;
    }
  }
  return nullptr;
}

DomNode* DomRuntime::AdoptNode(std::unique_ptr<DomNode> node) {
  DomNode* raw = node.get();
  orphans_.push_back(std::move(node));
  return raw;
}

bool DomRuntime::SetCurrentScriptFor(const std::string& source,
                                     const std::string& name) {
  doc_->current_script = nullptr;
  auto matches = [&](DomNode* node) -> bool {
    if (!node || node->type != DomNodeType::kElement ||
        node->tag != "script") {
      return false;
    }
    if (!name.empty()) {
      auto it = node->attrs.find("src");
      if (it != node->attrs.end() && !it->second.empty()) {
        if (name == it->second || name.find(it->second) != std::string::npos ||
            it->second.find(name) != std::string::npos) {
          return true;
        }
        const size_t slash = name.find_last_of('/');
        const size_t src_slash = it->second.find_last_of('/');
        const std::string base =
            slash == std::string::npos ? name : name.substr(slash + 1);
        const std::string src_base = src_slash == std::string::npos
                                         ? it->second
                                         : it->second.substr(src_slash + 1);
        if (base == src_base) return true;
      }
    }
    return !source.empty() && node->TextContent() == source;
  };
  std::function<DomNode*(DomNode*)> find = [&](DomNode* root) -> DomNode* {
    for (const auto& child : root->children) {
      if (matches(child.get())) return child.get();
      if (DomNode* found = find(child.get())) return found;
    }
    return nullptr;
  };
  DomNode* found = find(&doc_->root);
  if (!found) {
    for (const auto& node : orphans_) {
      if (matches(node.get())) {
        found = node.get();
        break;
      }
    }
  }
  if (!found) return false;
  doc_->current_script = found;
  return true;
}

v8::Local<v8::Object> DomRuntime::HtmlPrototypeForTag(
    const std::string& tag) {
  const char* name = nullptr;
  if (tag == "div") name = "HTMLDivElement";
  else if (tag == "span") name = "HTMLSpanElement";
  else if (tag == "script") name = "HTMLScriptElement";
  else if (tag == "style") name = "HTMLStyleElement";
  else if (tag == "input") name = "HTMLInputElement";
  else if (tag == "button") name = "HTMLButtonElement";
  else if (tag == "a") name = "HTMLAnchorElement";
  else if (tag == "img") name = "HTMLImageElement";
  else if (tag == "body") name = "HTMLBodyElement";
  else if (tag == "html") name = "HTMLHtmlElement";
  else if (tag == "head") name = "HTMLHeadElement";
  else if (tag == "link") name = "HTMLLinkElement";
  else if (tag == "meta") name = "HTMLMetaElement";
  else if (tag == "base") name = "HTMLBaseElement";
  else if (tag == "form") name = "HTMLFormElement";
  else if (tag == "iframe") name = "HTMLIFrameElement";
  else if (tag == "video") name = "HTMLVideoElement";
  else if (tag == "audio") name = "HTMLAudioElement";
  else if (tag == "table") name = "HTMLTableElement";
  else if (tag == "ul") name = "HTMLUListElement";
  else if (tag == "li") name = "HTMLLIElement";
  else if (tag == "p") name = "HTMLParagraphElement";
  else if (tag == "template") name = "HTMLTemplateElement";
  if (name) {
    auto it = html_protos_.find(name);
    if (it != html_protos_.end() && !it->second.IsEmpty()) {
      return it->second.Get(iso_);
    }
  }
  return html_element_proto_.Get(iso_);
}

namespace {

bool IsFormListedTag(const std::string& tag) {
  return tag == "button" || tag == "fieldset" || tag == "input" ||
         tag == "object" || tag == "output" || tag == "select" ||
         tag == "textarea" || tag == "img" || tag == "keygen";
}

DomNode* FindFormNamedControl(DomNode* form, const std::string& key) {
  if (!form || key.empty()) return nullptr;
  for (const auto& child : form->children) {
    if (child->type == DomNodeType::kElement) {
      if (IsFormListedTag(child->tag)) {
        auto id = child->attrs.find("id");
        if (id != child->attrs.end() && id->second == key) return child.get();
        auto nm = child->attrs.find("name");
        if (nm != child->attrs.end() && nm->second == key) return child.get();
      }
      if (DomNode* found = FindFormNamedControl(child.get(), key)) {
        return found;
      }
    }
  }
  return nullptr;
}

DomNode* FormNodeFromReceiver(v8::Local<v8::Object> obj) {
  if (obj.IsEmpty() || obj->InternalFieldCount() < 1) return nullptr;
  return static_cast<DomNode*>(obj->GetAlignedPointerFromInternalField(
      0, v8::kEmbedderDataTypeTagDefault));
}

v8::Intercepted FormNamedGetter(
    v8::Local<v8::Name> property,
    const v8::PropertyCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  if (!property->IsString()) return v8::Intercepted::kNo;
  DomNode* form = FormNodeFromReceiver(info.Holder());
  if (!form) return v8::Intercepted::kNo;
  v8::String::Utf8Value key(iso, property);
  if (!*key) return v8::Intercepted::kNo;
  DomNode* found = FindFormNamedControl(form, *key);
  if (!found) return v8::Intercepted::kNo;
  info.GetReturnValue().Set(found->runtime->Wrap(found));
  return v8::Intercepted::kYes;
}

v8::Intercepted FormNamedQuery(
    v8::Local<v8::Name> property,
    const v8::PropertyCallbackInfo<v8::Integer>& info) {
  v8::Isolate* iso = info.GetIsolate();
  if (!property->IsString()) return v8::Intercepted::kNo;
  DomNode* form = FormNodeFromReceiver(info.Holder());
  if (!form) return v8::Intercepted::kNo;
  v8::String::Utf8Value key(iso, property);
  if (!*key) return v8::Intercepted::kNo;
  if (!FindFormNamedControl(form, *key)) return v8::Intercepted::kNo;
  info.GetReturnValue().Set(
      v8::Integer::New(iso, static_cast<int>(v8::PropertyAttribute::None)));
  return v8::Intercepted::kYes;
}

v8::Intercepted FormNamedSetter(
    v8::Local<v8::Name> property, v8::Local<v8::Value> value,
    const v8::PropertyCallbackInfo<v8::Boolean>& info) {
  return v8::Intercepted::kNo;
}

v8::Intercepted FormNamedDeleter(
    v8::Local<v8::Name> property,
    const v8::PropertyCallbackInfo<v8::Boolean>& info) {
  return v8::Intercepted::kNo;
}

void FormNamedEnumerator(const v8::PropertyCallbackInfo<v8::Array>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  DomNode* form = FormNodeFromReceiver(info.Holder());
  std::vector<std::string> keys;
  std::function<void(DomNode*)> walk = [&](DomNode* node) {
    for (const auto& child : node->children) {
      if (child->type == DomNodeType::kElement) {
        if (IsFormListedTag(child->tag)) {
          for (const char* attr : {"id", "name"}) {
            auto it = child->attrs.find(attr);
            if (it != child->attrs.end() && !it->second.empty() &&
                std::find(keys.begin(), keys.end(), it->second) == keys.end()) {
              keys.push_back(it->second);
            }
          }
        }
        walk(child.get());
      }
    }
  };
  if (form) walk(form);
  v8::Local<v8::Array> out =
      v8::Array::New(iso, static_cast<int>(keys.size()));
  for (size_t i = 0; i < keys.size(); ++i) {
    out->Set(ctx, static_cast<uint32_t>(i), V8Str(iso, keys[i])).Check();
  }
  info.GetReturnValue().Set(out);
}

}  // namespace

v8::Local<v8::Value> DomRuntime::LookupWindowNamedProperty(
    const std::string& name) {
  if (name.empty() || !doc_) return v8::Local<v8::Value>();
  DomNode* found = nullptr;
  std::function<void(DomNode*)> walk = [&](DomNode* node) {
    if (found) return;
    for (const auto& child : node->children) {
      if (found) return;
      if (child->type == DomNodeType::kElement) {
        auto id = child->attrs.find("id");
        if (id != child->attrs.end() && id->second == name) {
          found = child.get();
          return;
        }
        const std::string& tag = child->tag;
        if (tag == "a" || tag == "area" || tag == "embed" || tag == "form" ||
            tag == "frameset" || tag == "img" || tag == "object") {
          auto nm = child->attrs.find("name");
          if (nm != child->attrs.end() && nm->second == name) {
            found = child.get();
            return;
          }
        }
        walk(child.get());
      }
    }
  };
  walk(&doc_->root);
  if (!found) return v8::Local<v8::Value>();
  return Wrap(found);
}

v8::Local<v8::Object> DomRuntime::Wrap(DomNode* node) {
  if (!node) return v8::Local<v8::Object>();
  if (!node->wrapper.IsEmpty()) return node->wrapper.Get(iso_);
  v8::Local<v8::Context> ctx = context();
  v8::Local<v8::Object> obj;
  if (node->type == DomNodeType::kElement && node->tag == "form") {
    if (form_instance_template_.IsEmpty()) {
      v8::Local<v8::ObjectTemplate> tpl = v8::ObjectTemplate::New(iso_);
      tpl->SetInternalFieldCount(1);
      tpl->SetHandler(v8::NamedPropertyHandlerConfiguration(
          FormNamedGetter, FormNamedSetter, FormNamedQuery, FormNamedDeleter,
          FormNamedEnumerator, v8::Local<v8::Value>(),
          v8::PropertyHandlerFlags::kOnlyInterceptStrings));
      form_instance_template_.Reset(iso_, tpl);
    }
    obj = form_instance_template_.Get(iso_)
              ->NewInstance(ctx)
              .ToLocalChecked();
    obj->SetAlignedPointerInInternalField(0, node,
                                          v8::kEmbedderDataTypeTagDefault);
  } else {
    obj = v8::Object::New(iso_);
  }
  node->wrapper.Reset(iso_, obj);
  v8::Local<v8::Object> prototype;
  if (node->type == DomNodeType::kElement) {
    prototype = node->tag == "canvas" ? canvas_proto_.Get(iso_)
                                      : HtmlPrototypeForTag(node->tag);
  } else if (node->type == DomNodeType::kDocument) {
    prototype = html_document_proto_.IsEmpty()
                    ? document_proto_.Get(iso_)
                    : html_document_proto_.Get(iso_);
  } else if (node->type == DomNodeType::kText) {
    prototype = text_proto_.Get(iso_);
  } else if (node->type == DomNodeType::kComment) {
    prototype = comment_proto_.Get(iso_);
  } else {
    prototype = fragment_proto_.Get(iso_);
  }
  if (!prototype.IsEmpty()) {
    obj->SetPrototype(ctx, prototype).Check();
  }
  obj->SetPrivate(ctx, NodeKey(iso_),
                  v8::External::New(iso_, node,
                                    v8::kExternalPointerTypeTagDefault))
      .Check();

  return obj;
}

// Document APIs live on Document.prototype (matching Chrome), not on each
// document instance.  This keeps Object.getOwnPropertyNames(document) small
// and makes document.hasOwnProperty('createElement') false.
void AttachDocumentPrototypeApis(v8::Local<v8::Context> ctx,
                                 v8::Local<v8::Object> proto) {
  AttachProp(ctx, proto, "documentElement", DocumentElementGetter);
  AttachProp(ctx, proto, "head", DocumentHeadGetter);
  AttachProp(ctx, proto, "body", DocumentBodyGetter);
  AttachProp(ctx, proto, "title", DocumentTitleGetter, DocumentTitleSetter);
  AttachProp(ctx, proto, "URL", DocumentUrlGetter);
  AttachProp(ctx, proto, "documentURI", DocumentUrlGetter);
  AttachProp(ctx, proto, "readyState", DocumentReadyStateGetter);
  AttachProp(ctx, proto, "compatMode", DocumentCompatModeGetter);
  AttachProp(ctx, proto, "cookie", DocumentCookieGetter, DocumentCookieSetter);
  AttachProp(ctx, proto, "currentScript", CurrentScriptGetter);
  AttachProp(ctx, proto, "scripts", ScriptsGetter);
  AttachProp(ctx, proto, "styleSheets", EmptyArrayGetter);
  AttachMethod(ctx, proto, "createElement", CreateElement, 1);
  AttachMethod(ctx, proto, "createTextNode", CreateTextNode, 1);
  AttachMethod(ctx, proto, "createComment", CreateComment, 1);
  AttachMethod(ctx, proto, "createDocumentFragment", CreateDocumentFragment, 0);
  AttachMethod(ctx, proto, "getElementById", GetElementById, 1);
  AttachMethod(ctx, proto, "getElementsByTagName", GetElementsByTagName, 1);
  AttachMethod(ctx, proto, "getElementsByClassName", GetElementsByClassName, 1);
  AttachMethod(ctx, proto, "write", DocumentWrite, 1);
  AttachMethod(ctx, proto, "writeln", DocumentWrite, 1);
  AttachMethod(ctx, proto, "open", DocumentOpen, 0);
  AttachMethod(ctx, proto, "close", DocumentClose, 0);
  AttachMethod(ctx, proto, "createEvent", CreateEvent, 1);
}

void AttachNodePrototypeApis(v8::Local<v8::Context> ctx,
                             v8::Local<v8::Object> proto) {
  AttachProp(ctx, proto, "nodeType", NodeTypeGetter);
  AttachProp(ctx, proto, "nodeName", NodeNameGetter);
  AttachProp(ctx, proto, "nodeValue", NodeValueGetter, NodeValueSetter);
  AttachProp(ctx, proto, "textContent", TextContentGetter, TextContentSetter);
  AttachProp(ctx, proto, "parentNode", ParentNodeGetter);
  AttachProp(ctx, proto, "parentElement", ParentElementGetter);
  AttachProp(ctx, proto, "childNodes", ChildNodesGetter);
  AttachProp(ctx, proto, "firstChild", FirstChildGetter);
  AttachProp(ctx, proto, "lastChild", LastChildGetter);
  AttachProp(ctx, proto, "ownerDocument", OwnerDocumentGetter);
  AttachProp(ctx, proto, "isConnected", IsConnectedGetter);
  AttachMethod(ctx, proto, "appendChild",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 DomNode* parent = ThisNode(info);
                 DomNode* child =
                     info.Length() >= 1 ? UnwrapNode(info[0]) : nullptr;
                 if (!parent || !child || child == parent) return;
                 for (DomNode* n = parent; n; n = n->parent) {
                   if (n == child) return;
                 }
                 auto holder = parent->runtime->DetachNode(child);
                 if (!holder) return;
                 DomNode* raw = parent->Append(std::move(holder));
                 raw->runtime->ScheduleDynamicScripts(raw);
                 info.GetReturnValue().Set(raw->runtime->Wrap(raw));
               },
               1);
  AttachMethod(ctx, proto, "insertBefore",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 DomNode* parent = ThisNode(info);
                 DomNode* child =
                     info.Length() >= 1 ? UnwrapNode(info[0]) : nullptr;
                 DomNode* ref =
                     info.Length() >= 2 ? UnwrapNode(info[1]) : nullptr;
                 if (!parent || !child || child == parent) return;
                 auto holder = parent->runtime->DetachNode(child);
                 if (!holder) return;
                 holder->parent = parent;
                 size_t index = parent->children.size();
                 if (ref) {
                   for (size_t i = 0; i < parent->children.size(); ++i) {
                     if (parent->children[i].get() == ref) {
                       index = i;
                       break;
                     }
                   }
                 }
                 DomNode* raw = holder.get();
                 parent->children.insert(
                     parent->children.begin() + static_cast<ptrdiff_t>(index),
                     std::move(holder));
                 raw->runtime->ScheduleDynamicScripts(raw);
                 info.GetReturnValue().Set(raw->runtime->Wrap(raw));
               },
               2);
  AttachMethod(ctx, proto, "removeChild",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 DomNode* parent = ThisNode(info);
                 DomNode* child =
                     info.Length() >= 1 ? UnwrapNode(info[0]) : nullptr;
                 if (!parent || !child || child->parent != parent) return;
                 auto holder = parent->runtime->DetachNode(child);
                 if (!holder) return;
                 DomNode* raw = holder.get();
                 parent->runtime->orphans_.push_back(std::move(holder));
                 info.GetReturnValue().Set(raw->runtime->Wrap(raw));
               },
               1);
  AttachMethod(ctx, proto, "cloneNode",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 DomNode* node = ThisNode(info);
                 if (!node || !node->runtime) return;
                 const bool deep = info.Length() >= 1 &&
                                   info[0]->BooleanValue(info.GetIsolate());
                 std::function<std::unique_ptr<DomNode>(const DomNode*)> clone =
                     [&](const DomNode* source) -> std::unique_ptr<DomNode> {
                   auto out = std::make_unique<DomNode>();
                   out->type = source->type;
                   out->tag = source->tag;
                   out->attrs = source->attrs;
                   out->data = source->data;
                   out->style = source->style;
                   out->runtime = source->runtime;
                   if (deep) {
                     for (const auto& child : source->children) {
                       out->Append(clone(child.get()));
                     }
                   }
                   return out;
                 };
                 DomNode* raw = node->runtime->AdoptNode(clone(node));
                 info.GetReturnValue().Set(raw->runtime->Wrap(raw));
               },
               1);
  AttachMethod(ctx, proto, "hasChildNodes",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 DomNode* node = ThisNode(info);
                 info.GetReturnValue().Set(v8::Boolean::New(
                     info.GetIsolate(), node && !node->children.empty()));
               },
               0);
  AttachMethod(ctx, proto, "contains",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 DomNode* node = ThisNode(info);
                 DomNode* other =
                     info.Length() >= 1 ? UnwrapNode(info[0]) : nullptr;
                 bool found = false;
                 for (DomNode* n = other; n; n = n->parent) {
                   if (n == node) {
                     found = true;
                     break;
                   }
                 }
                 info.GetReturnValue().Set(
                     v8::Boolean::New(info.GetIsolate(), found));
               },
               1);
  AttachMethod(ctx, proto, "querySelector", QuerySelectorFn, 1);
  AttachMethod(ctx, proto, "querySelectorAll", QuerySelectorAllFn, 1);
}

void ElementClassListGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  DomNode* node = ThisNode(info);
  if (!node) return;
  if (node->class_list.IsEmpty()) {
    v8::Local<v8::Object> class_list = v8::Object::New(iso);
    AttachMethod(ctx, class_list, "add", ClassListAdd, 1);
    AttachMethod(ctx, class_list, "remove", ClassListRemove, 1);
    AttachMethod(ctx, class_list, "contains", ClassListContains, 1);
    AttachMethod(ctx, class_list, "toggle", ClassListToggle, 1);
    AttachProp(ctx, class_list, "value", ClassListValueGetter);
    AttachProp(ctx, class_list, "length", ClassListLengthGetter);
    class_list
        ->SetPrivate(ctx, NodeKey(iso),
                     v8::External::New(iso, node,
                                       v8::kExternalPointerTypeTagDefault))
        .Check();
    node->class_list.Reset(iso, class_list);
  }
  info.GetReturnValue().Set(node->class_list.Get(iso));
}

void ElementStyleGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  DomNode* node = ThisNode(info);
  if (!node) return;
  if (node->style_obj.IsEmpty()) {
    v8::Local<v8::Object> style = v8::Object::New(iso);
    AttachProp(ctx, style, "cssText", StyleCssTextGetter, StyleCssTextSetter);
    AttachMethod(ctx, style, "getPropertyValue", StyleGetProperty, 1);
    AttachMethod(ctx, style, "setProperty", StyleSetProperty, 2);
    AttachMethod(ctx, style, "removeProperty", StyleRemoveProperty, 1);
    style
        ->SetPrivate(ctx, NodeKey(iso),
                     v8::External::New(iso, node,
                                       v8::kExternalPointerTypeTagDefault))
        .Check();
    node->style_obj.Reset(iso, style);
  }
  info.GetReturnValue().Set(node->style_obj.Get(iso));
}

void ElementDatasetGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  if (!node) return;
  if (node->dataset_obj.IsEmpty()) {
    node->dataset_obj.Reset(iso, v8::Object::New(iso));
  }
  info.GetReturnValue().Set(node->dataset_obj.Get(iso));
}

void ElementAttributesGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  DomNode* node = ThisNode(info);
  if (!node) return;
  if (node->attributes_obj.IsEmpty()) {
    node->attributes_obj.Reset(iso, v8::Array::New(iso, 0));
  }
  info.GetReturnValue().Set(node->attributes_obj.Get(iso));
}

void AttachElementPrototypeApis(v8::Local<v8::Context> ctx,
                                v8::Local<v8::Object> proto) {
  AttachProp(ctx, proto, "classList", ElementClassListGetter);
  AttachProp(ctx, proto, "style", ElementStyleGetter);
  AttachProp(ctx, proto, "dataset", ElementDatasetGetter);
  AttachProp(ctx, proto, "attributes", ElementAttributesGetter);
  AttachProp(ctx, proto, "tagName", TagNameGetter);
  AttachProp(ctx, proto, "id", IdGetter, IdSetter);
  AttachProp(ctx, proto, "className", ClassNameGetter, ClassNameSetter);
  AttachProp(ctx, proto, "innerHTML", InnerHtmlGetter, InnerHtmlSetter);
  AttachProp(ctx, proto, "outerHTML", OuterHtmlGetter);
  AttachProp(ctx, proto, "innerText", TextContentGetter, TextContentSetter);
  AttachProp(ctx, proto, "children", ChildrenGetter);
  AttachProp(ctx, proto, "childElementCount", ChildElementCountGetter);
  AttachProp(ctx, proto, "firstElementChild", FirstElementChildGetter);
  AttachProp(ctx, proto, "lastElementChild", LastElementChildGetter);
  AttachProp(ctx, proto, "nextElementSibling", NextElementSiblingGetter);
  AttachProp(ctx, proto, "previousElementSibling", PreviousElementSiblingGetter);
  AttachProp(ctx, proto, "value", ValueGetter, ValueSetter);
  AttachProp(ctx, proto, "checked", CheckedGetter, CheckedSetter);
  AttachProp(ctx, proto, "href", HrefGetter, HrefSetter);
  AttachProp(ctx, proto, "src", SrcGetter, SrcSetter);
  AttachProp(ctx, proto, "offsetWidth", ZeroGetter);
  AttachProp(ctx, proto, "offsetHeight", ZeroGetter);
  AttachProp(ctx, proto, "clientWidth", ZeroGetter);
  AttachProp(ctx, proto, "clientHeight", ZeroGetter);
  AttachMethod(ctx, proto, "getAttribute", GetAttribute, 1);
  AttachMethod(ctx, proto, "setAttribute", SetAttribute, 2);
  AttachMethod(ctx, proto, "removeAttribute", RemoveAttribute, 1);
  AttachMethod(ctx, proto, "hasAttribute", HasAttribute, 1);
  AttachMethod(ctx, proto, "getAttributeNames", GetAttributeNames, 0);
  AttachMethod(ctx, proto, "getElementsByTagName", GetElementsByTagName, 1);
  AttachMethod(ctx, proto, "getElementsByClassName", GetElementsByClassName, 1);
  AttachMethod(ctx, proto, "matches", MatchesFn, 1);
  AttachMethod(ctx, proto, "closest", Closest, 1);
  AttachMethod(ctx, proto, "getBoundingClientRect", EmptyRectGetter, 0);
  AttachMethod(ctx, proto, "insertAdjacentHTML", InsertAdjacentHtml, 2);
  AttachMethod(ctx, proto, "click", Click, 0);
  AttachMethod(ctx, proto, "focus", Focus, 0);
  AttachMethod(ctx, proto, "blur", Blur, 0);
}

void AttachCharacterDataApis(v8::Local<v8::Context> ctx,
                             v8::Local<v8::Object> proto) {
  AttachProp(ctx, proto, "data", NodeValueGetter, NodeValueSetter);
  AttachProp(ctx, proto, "length", DataLengthGetter);
}

void DomRuntime::ResetDocument(const std::string& url) {
  all_synced_ = false;
  all_document_count_ = 0;
  if (doc_) trash_.push_back(std::move(doc_));
  doc_ = std::make_unique<DomDocument>();
  doc_->root.type = DomNodeType::kDocument;
  doc_->root.runtime = this;
  doc_->url = url;
  auto html = std::make_unique<DomNode>();
  html->type = DomNodeType::kElement;
  html->tag = "html";
  html->runtime = this;
  auto head = std::make_unique<DomNode>();
  head->type = DomNodeType::kElement;
  head->tag = "head";
  head->runtime = this;
  auto body = std::make_unique<DomNode>();
  body->type = DomNodeType::kElement;
  body->tag = "body";
  body->runtime = this;
  doc_->html = html.get();
  doc_->head = head.get();
  doc_->body = body.get();
  html->Append(std::move(head));
  html->Append(std::move(body));
  doc_->root.Append(std::move(html));
  document_.Reset();
  v8::Local<v8::Object> document = Wrap(&doc_->root);
  document_.Reset(iso_, document);
  if (!html_dda_.IsEmpty()) {
    Set(context(), document, "all", html_dda_.Get(iso_));
  }
  v8::Local<v8::Object> window = window_object();
  if (!window.IsEmpty()) {
    Set(context(), window, "document", document);
    if (env_) InstallExtraDocumentApis(iso_, context(), window, env_);
  }
}

void DomRuntime::RefreshDocumentPointers() {
  if (!doc_ || !doc_->html) return;
  DomNode* head = nullptr;
  DomNode* body = nullptr;
  for (const auto& child : doc_->html->children) {
    if (child->type != DomNodeType::kElement) continue;
    if (child->tag == "head") head = child.get();
    if (child->tag == "body") body = child.get();
  }
  if (!head) {
    auto node = std::make_unique<DomNode>();
    node->type = DomNodeType::kElement;
    node->tag = "head";
    node->runtime = this;
    head = doc_->html->Append(std::move(node));
  }
  if (!body) {
    auto node = std::make_unique<DomNode>();
    node->type = DomNodeType::kElement;
    node->tag = "body";
    node->runtime = this;
    body = doc_->html->Append(std::move(node));
  }
  doc_->head = head;
  doc_->body = body;
}



