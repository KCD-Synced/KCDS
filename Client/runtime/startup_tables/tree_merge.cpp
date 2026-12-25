#include "tree_merge.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <utility>

namespace kcds::runtime::startup_tables {
namespace {

// A table's tree nests a few dozen levels at most; deeper text is not a table.
constexpr int kDeepest = 256;

// A piece of the text: an element, or anything else kept as written (white space, a comment,
// the declaration, text).
struct Node {
  bool element = false;
  std::string text;  // the raw text of a non-element; an element's tag
  std::vector<std::pair<std::string, std::string>> attributes;  // values as written (escaped)
  std::vector<char> quotes;                                     // each value's quote
  std::vector<Node> children;
  bool self_closing = false;
};

class Parser {
 public:
  explicit Parser(const std::string& text) : text_(text) {
  }

  // The nodes up to the end of the text; false when it is not well-formed.
  bool document(std::vector<Node>& nodes) {
    std::string closing;
    return content(nodes, closing, 0) && closing.empty() && at_ == text_.size();
  }

 private:
  bool starts(const char* prefix) const {
    return text_.compare(at_, std::char_traits<char>::length(prefix), prefix) == 0;
  }

  bool raw_until(const char* end, std::vector<Node>& nodes) {
    const std::size_t found = text_.find(end, at_);
    if (found == std::string::npos) {
      return false;
    }
    const std::size_t stop = found + std::char_traits<char>::length(end);
    Node node;
    node.text = text_.substr(at_, stop - at_);
    nodes.push_back(std::move(node));
    at_ = stop;
    return true;
  }

  std::string name() {
    const std::size_t start = at_;
    while (at_ < text_.size()) {
      const char c = text_[at_];
      if (std::isspace(static_cast<unsigned char>(c)) || c == '/' || c == '>' || c == '=') {
        break;
      }
      ++at_;
    }
    return text_.substr(start, at_ - start);
  }

  void skip_space() {
    while (at_ < text_.size() && std::isspace(static_cast<unsigned char>(text_[at_]))) {
      ++at_;
    }
  }

  // The nodes of an element's content (or the document) until its end tag, whose name is left in
  // `closing` ("" at the end of the text).
  bool content(std::vector<Node>& nodes, std::string& closing, int depth) {
    if (depth > kDeepest) {
      return false;
    }
    while (at_ < text_.size()) {
      if (starts("<!--")) {
        if (!raw_until("-->", nodes)) {
          return false;
        }
      } else if (starts("<![CDATA[")) {
        if (!raw_until("]]>", nodes)) {
          return false;
        }
      } else if (starts("<?")) {
        if (!raw_until("?>", nodes)) {
          return false;
        }
      } else if (starts("<!")) {
        if (!raw_until(">", nodes)) {
          return false;
        }
      } else if (starts("</")) {
        at_ += 2;
        closing = name();
        skip_space();
        if (closing.empty() || at_ >= text_.size() || text_[at_] != '>') {
          return false;
        }
        ++at_;
        return true;
      } else if (text_[at_] == '<') {
        Node node;
        if (!element(node, depth)) {
          return false;
        }
        nodes.push_back(std::move(node));
      } else {
        const std::size_t next = text_.find('<', at_);
        const std::size_t stop = next == std::string::npos ? text_.size() : next;
        Node node;
        node.text = text_.substr(at_, stop - at_);
        nodes.push_back(std::move(node));
        at_ = stop;
      }
    }
    closing.clear();
    return true;
  }

  bool element(Node& node, int depth) {
    ++at_;  // '<'
    node.element = true;
    node.text = name();
    if (node.text.empty()) {
      return false;
    }
    while (true) {
      skip_space();
      if (at_ >= text_.size()) {
        return false;
      }
      if (starts("/>")) {
        at_ += 2;
        node.self_closing = true;
        return true;
      }
      if (text_[at_] == '>') {
        ++at_;
        break;
      }
      const std::string key = name();
      skip_space();
      if (key.empty() || at_ >= text_.size() || text_[at_] != '=') {
        return false;
      }
      ++at_;
      skip_space();
      if (at_ >= text_.size() || (text_[at_] != '"' && text_[at_] != '\'')) {
        return false;
      }
      const char quote = text_[at_++];
      const std::size_t end = text_.find(quote, at_);
      if (end == std::string::npos) {
        return false;
      }
      node.attributes.emplace_back(key, text_.substr(at_, end - at_));
      node.quotes.push_back(quote);
      at_ = end + 1;
    }
    std::string closing;
    if (!content(node.children, closing, depth + 1)) {
      return false;
    }
    return closing == node.text;
  }

  const std::string& text_;
  std::size_t at_ = 0;
};

void write(const Node& node, std::string& out) {
  if (!node.element) {
    out += node.text;
    return;
  }
  out += '<';
  out += node.text;
  for (std::size_t index = 0; index < node.attributes.size(); ++index) {
    const char quote = index < node.quotes.size() ? node.quotes[index] : '"';
    out += ' ';
    out += node.attributes[index].first;
    out += '=';
    out += quote;
    out += node.attributes[index].second;
    out += quote;
  }
  if (node.self_closing && node.children.empty()) {
    out += " />";
    return;
  }
  out += '>';
  for (const Node& child : node.children) {
    write(child, out);
  }
  out += "</";
  out += node.text;
  out += '>';
}

const std::string* attribute(const Node& node, const char* key) {
  for (const auto& [name, value] : node.attributes) {
    if (name == key) {
      return &value;
    }
  }
  return nullptr;
}

// The patch element's attributes added to the table element's, a value of the same key replacing.
void merge_attributes(Node& into, const Node& from) {
  for (std::size_t index = 0; index < from.attributes.size(); ++index) {
    const auto& [key, value] = from.attributes[index];
    bool replaced = false;
    for (std::size_t own = 0; own < into.attributes.size(); ++own) {
      if (into.attributes[own].first == key) {
        into.attributes[own].second = value;
        into.quotes[own] = from.quotes[index];
        replaced = true;
        break;
      }
    }
    if (!replaced) {
      into.attributes.emplace_back(key, value);
      into.quotes.push_back(from.quotes[index]);
    }
  }
}

bool has_named_child(const Node& node) {
  return std::any_of(node.children.begin(), node.children.end(), [](const Node& child) {
    return child.element && attribute(child, "Name") != nullptr;
  });
}

bool has_element_child(const Node& node) {
  return std::any_of(node.children.begin(), node.children.end(),
                     [](const Node& child) { return child.element; });
}

void add_child(Node& parent, const Node& child) {
  if (parent.self_closing) {
    parent.self_closing = false;
  }
  Node line;
  line.text = "\n";
  parent.children.push_back(std::move(line));
  parent.children.push_back(child);
}

void merge_children(Node& into, const Node& from) {
  for (const Node& patch : from.children) {
    if (!patch.element) {
      continue;
    }
    const std::string* name = attribute(patch, "Name");
    if (name) {
      // The element of the same tag and Name, else a new one.
      Node* same = nullptr;
      for (Node& own : into.children) {
        const std::string* own_name = own.element ? attribute(own, "Name") : nullptr;
        if (own.element && own.text == patch.text && own_name && *own_name == *name) {
          same = &own;
          break;
        }
      }
      if (!same) {
        add_child(into, patch);
        continue;
      }
      merge_attributes(*same, patch);
      merge_children(*same, patch);
      continue;
    }
    // Without a Name: the one element of that tag, a list of named nodes merged, any other
    // list replaced.
    Node* same = nullptr;
    int count = 0;
    for (Node& own : into.children) {
      if (own.element && own.text == patch.text) {
        same = &own;
        ++count;
      }
    }
    if (count != 1) {
      add_child(into, patch);
      continue;
    }
    if (has_named_child(patch) || !has_element_child(patch)) {
      merge_attributes(*same, patch);
      merge_children(*same, patch);
    } else {
      *same = patch;
    }
  }
}

Node* root_of(std::vector<Node>& nodes) {
  for (Node& node : nodes) {
    if (node.element) {
      return &node;
    }
  }
  return nullptr;
}

std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) { return char(std::tolower(c)); });
  return text;
}

}  // namespace

std::optional<std::string> merge_tree_patches(const std::string& table,
                                              const std::vector<std::string>& patches) {
  std::vector<Node> document;
  if (!Parser(table).document(document)) {
    return std::nullopt;
  }
  Node* root = root_of(document);
  if (!root) {
    return std::nullopt;
  }
  for (const std::string& text : patches) {
    std::vector<Node> patch;
    if (!Parser(text).document(patch)) {
      return std::nullopt;
    }
    const Node* patch_root = root_of(patch);
    if (!patch_root || patch_root->text != root->text) {
      return std::nullopt;
    }
    merge_children(*root, *patch_root);
  }
  std::string out;
  out.reserve(table.size());
  for (const Node& node : document) {
    write(node, out);
  }
  return out;
}

bool is_tree_patch(const std::string& path) {
  std::string game_path = lower(path);
  std::replace(game_path.begin(), game_path.end(), '\\', '/');
  const std::string folder = "libs/tables/character/";
  const std::string prefix = "charactercomponent__";
  if (game_path.rfind(folder, 0) != 0) {
    return false;
  }
  const std::string file = game_path.substr(folder.size());
  return file.rfind(prefix, 0) == 0 && file.size() > prefix.size() + 4 &&
         file.compare(file.size() - 4, 4, ".xml") == 0 && file.find('/') == std::string::npos;
}

}  // namespace kcds::runtime::startup_tables
