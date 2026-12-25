#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <v8.h>

#include "src/python/py_compat.h"

struct ContextEnv;

enum class DomNodeType { kDocument, kFragment, kElement, kText, kComment };

struct EventListener {
  v8::Global<v8::Function> callback;
  bool capture = false;
  bool once = false;
  bool passive = false;
  bool removed = false;
};

struct EventTargetState {
  std::map<std::string, std::vector<EventListener>> listeners;
};

struct DomNode {
  DomNodeType type = DomNodeType::kElement;
  DomNode* parent = nullptr;
  std::vector<std::unique_ptr<DomNode>> children;
  std::string tag;                              // lowercase element name
  std::map<std::string, std::string> attrs;     // lowercase attribute names
  std::string data;                             // text/comment data
  std::string style;                            // inline style cache
  bool script_started = false;                  // dynamic script already started
  class DomRuntime* runtime = nullptr;
  v8::Global<v8::Object> wrapper;
  v8::Global<v8::Object> class_list;
  v8::Global<v8::Object> style_obj;
  v8::Global<v8::Object> dataset_obj;
  v8::Global<v8::Object> attributes_obj;
  EventTargetState events;

  DomNode* Append(std::unique_ptr<DomNode> child);
  void Remove(DomNode* child);
  bool IsElement() const { return type == DomNodeType::kElement; }
  bool IsText() const { return type == DomNodeType::kText; }
  std::string TextContent() const;
  void SetTextContent(const std::string& text);
  bool SubtreeHasWrapper() const;
  std::string InnerHtml() const;
  void SetInnerHtml(const std::string& html);
  std::string OuterHtml() const;
  DomNode* FindFirst(bool (*pred)(const DomNode*, void*), void* data) const;
  void ForEach(bool (*visit)(DomNode*, void*), void* data);
};

struct DomDocument {
  DomNode root;
  DomNode* html = nullptr;
  DomNode* head = nullptr;
  DomNode* body = nullptr;
  std::string url;
  std::string ready_state = "complete";
  DomNode* current_script = nullptr;
};

struct EventState {
  bool propagation_stopped = false;
  bool immediate_stopped = false;
  bool default_prevented = false;
  bool trusted = false;
  DomNode* target = nullptr;
};

class DomRuntime {
 public:
  static DomRuntime* Install(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                             ContextEnv* env);
  DomRuntime(v8::Isolate* iso, v8::Local<v8::Context> ctx, ContextEnv* env);
  ~DomRuntime();

  DomRuntime(const DomRuntime&) = delete;
  DomRuntime& operator=(const DomRuntime&) = delete;

  v8::Local<v8::Object> document_object() const;
  v8::Local<v8::Value> LookupWindowNamedProperty(const std::string& name);
  DomDocument* document() const { return doc_.get(); }
  ContextEnv* env() const { return env_; }
  v8::Isolate* isolate() const { return iso_; }
  v8::Local<v8::Context> context() const { return ctx_.Get(iso_); }

  v8::Local<v8::Object> Wrap(DomNode* node);
  v8::Local<v8::Object> HtmlPrototypeForTag(const std::string& tag);
  DomNode* Unwrap(v8::Local<v8::Value> value);
  DomNode* AdoptNode(std::unique_ptr<DomNode> node);
  std::unique_ptr<DomNode> DetachNode(DomNode* node);
  // Detaches children that still have JS wrappers and keeps them alive in
  // retired_ so a later access through a retained wrapper cannot touch freed
  // memory.  Subtrees never exposed to script are destroyed immediately.
  void RetireChildren(std::vector<std::unique_ptr<DomNode>>* children);
  void DispatchClick(DomNode* node);
  void DispatchInput(v8::Local<v8::Object> init, bool pointer);
  bool SetCurrentScriptFor(const std::string& source,
                           const std::string& name);

  // page.load
  bool Load(v8::Local<v8::Context> ctx, const std::string& base_url,
            const std::string& html,
            const std::map<std::string, std::string>& resources,
            const std::vector<std::pair<std::string, std::string>>& headers);

  // Event helper used by trusted input and page lifecycle.
  void Dispatch(DomNode* target, v8::Local<v8::Object> event, bool trusted);
  void DispatchWindow(const char* type, bool bubbles, bool cancelable);
  void DispatchDocument(const char* type, bool bubbles, bool cancelable);

  EventTargetState* window_events() { return &window_events_; }
  void SetWindowObject(v8::Local<v8::Object> window) { window_.Reset(iso_, window); }
  v8::Local<v8::Object> window_object() const { return window_.Get(iso_); }

  v8::Local<v8::Function> event_ctor() const { return event_ctor_.Get(iso_); }
  v8::Local<v8::Function> mouse_event_ctor() const {
    return mouse_event_ctor_.Get(iso_);
  }
  v8::Local<v8::Function> pointer_event_ctor() const {
    return pointer_event_ctor_.Get(iso_);
  }
  v8::Local<v8::Function> message_event_ctor() const {
    return message_event_ctor_.Get(iso_);
  }

  void RunScript(const std::string& source, const std::string& name,
                 DomNode* script_node);

  std::string ResolveUrl(const std::string& base, const std::string& relative);

  // XHR netLog
  void RecordNetRequest(v8::Local<v8::Context> ctx, v8::Local<v8::Object> entry);

  void InstallPrototypes(v8::Local<v8::Context> ctx);
  void RefreshDocumentPointers();
  void ResetDocument(const std::string& url);
  void SyncAllCollection(bool bind = true);
  void ParseInto(DomNode* parent, const std::string& html, bool fragment);
  void ExecuteScript(DomNode* script);
  void ScheduleDynamicScripts(DomNode* root);
  void ExecuteDynamicScriptNow(DomNode* script);
  void FlushPendingDynamicScripts();
  bool IsNodeConnected(const DomNode* node) const;
  DomNode* FindById(DomNode* root, const std::string& id);
  DomNode* QuerySelector(DomNode* root, const std::string& selector, bool first,
                         std::vector<DomNode*>* out);
  void Serialize(DomNode* node, std::string* out) const;
  v8::Local<v8::Object> MakeEvent(v8::Local<v8::Context> ctx,
                                 const char* type, bool bubbles,
                                 bool cancelable, bool trusted);
  v8::Local<v8::Object> MakeMouseEvent(v8::Local<v8::Context> ctx,
                                      const char* type, bool bubbles,
                                      bool cancelable, bool trusted);
  v8::Local<v8::Object> MakeMessageEvent(v8::Local<v8::Context> ctx,
                                        const char* type,
                                        v8::Local<v8::Value> data);
  EventTargetState* StateFor(v8::Local<v8::Value> value);
  void InvokeEvent(DomNode* target, v8::Local<v8::Object> event,
                   bool trusted);
  void ApplyListeners(DomNode* node, v8::Local<v8::Object> event, int phase);

  v8::Isolate* iso_ = nullptr;
  v8::Global<v8::Context> ctx_;
  ContextEnv* env_ = nullptr;
  std::unique_ptr<DomDocument> doc_;
  std::vector<std::unique_ptr<DomDocument>> trash_;
  std::vector<std::unique_ptr<DomNode>> orphans_;
  std::vector<std::unique_ptr<DomNode>> retired_;
  std::vector<std::unique_ptr<EventState>> event_states_;
  std::map<std::string, std::string> resources_;
  v8::Global<v8::Object> document_;
  v8::Global<v8::Value> html_dda_;
  int all_count_ = 0;
  int all_document_count_ = 0;
  std::vector<DomNode*> all_nodes_;
  bool all_synced_ = false;
  bool suppress_scripts_ = false;
  int script_run_depth_ = 0;
  bool flushing_dynamic_scripts_ = false;
  std::vector<DomNode*> pending_dynamic_scripts_;
  v8::Global<v8::Object> window_;
  EventTargetState window_events_;
  v8::Global<v8::Function> event_ctor_;
  v8::Global<v8::Function> mouse_event_ctor_;
  v8::Global<v8::Function> pointer_event_ctor_;
  v8::Global<v8::Function> message_event_ctor_;
  v8::Global<v8::Object> node_proto_;
  v8::Global<v8::Object> element_proto_;
  v8::Global<v8::Object> html_element_proto_;
  v8::Global<v8::Object> canvas_proto_;
  v8::Global<v8::Object> document_proto_;
  v8::Global<v8::Object> html_document_proto_;
  v8::Global<v8::Object> event_target_proto_;
  v8::Global<v8::Object> window_proto_;
  v8::Global<v8::Object> text_proto_;
  v8::Global<v8::Object> comment_proto_;
  v8::Global<v8::Object> fragment_proto_;
  std::map<std::string, v8::Global<v8::Object>> html_protos_;
  v8::Global<v8::ObjectTemplate> form_instance_template_;
  int next_event_id_ = 1;
};

