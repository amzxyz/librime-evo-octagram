#include "gram_db.h"
#include "gram_encoding.h"
#include "octagram.h"
#include <algorithm>
#include <rime/config.h>
#include <rime/resource.h>
#include <rime/service.h>
#include <utf8.h>

namespace rime {

struct GrammarConfig {
  int collocation_max_length = 4;
  int collocation_min_length = 3;
  double collocation_penalty = -12;
  double non_collocation_penalty = -12;
  double weak_collocation_penalty = -24;
  double rear_penalty = -18;
};

namespace {
const ResourceType kModelResource = {"gram_db", "", grammar::kModelSuffix};
}  // namespace

Octagram::Octagram(Config* config,
                   OctagramComponent* component,
                   const vector<string>* sections)
    : config_(std::make_unique<GrammarConfig>()) {
  string language;
  if (config) {
    if (!config->GetString("grammar/language", &language))
      return;
    config->GetInt("grammar/collocation_max_length",
                   &config_->collocation_max_length);
    config->GetInt("grammar/collocation_min_length",
                   &config_->collocation_min_length);
    config->GetDouble("grammar/collocation_penalty",
                      &config_->collocation_penalty);
    config->GetDouble("grammar/non_collocation_penalty",
                      &config_->non_collocation_penalty);
    config->GetDouble("grammar/weak_collocation_penalty",
                      &config_->weak_collocation_penalty);
    config->GetDouble("grammar/rear_penalty", &config_->rear_penalty);
  }
  if (!language.empty()) {
    db_ = component->GetDb(language);
    if (db_) {
      if (sections) {
        if (!db_->SelectSections(*sections, &sections_))
          db_.reset();
      } else {
        sections_ = db_->all_sections();
      }
    }
  }
}

Octagram::~Octagram() {}

inline static double scale_value(int value) {
  return value >= 0 ? double(value) / GramDb::kValueScale : -1;
}

inline static const char* str_begin(const string& str) {
  return str.c_str();
}

inline static const char* str_end(const string& str) {
  return str.c_str() + str.length();
}

inline static const char* last_n_unicode(const string& str,
                                         int max,
                                         int& out_count) {
  const char* begin = str_begin(str);
  const char* p = str_end(str);
  out_count = 0;
  while (p != begin && out_count < max) {
    utf8::unchecked::prior(p);
    ++out_count;
  }
  return p;
}

inline static const char* first_n_unicode(const string& str,
                                          int max,
                                          int& out_count) {
  const char* p = str_begin(str);
  const char* end = str_end(str);
  out_count = 0;
  while (p != end && out_count < max) {
    utf8::unchecked::next(p);
    ++out_count;
  }
  return p;
}

namespace {

int SideLength(const GrammarConfig& config) {
  return (std::min)(grammar::kMaxEncodedUnicode,
                    config.collocation_max_length - 1);
}

template <class Lookup>
double ScoreWord(const GrammarConfig& config,
                 const GramDb& db,
                 const GramDb::SectionList& sections,
                 int n,
                 int context_len,
                 const string& word,
                 bool is_rear,
                 Lookup lookup) {
  if (!context_len || word.empty())
    return config.non_collocation_penalty;
  double result = config.non_collocation_penalty;
  GramDb::Match matches[GramDb::kMaxResults];
  int word_query_len = 0;
  const char* word_end = first_n_unicode(word, n, word_query_len);
  const string word_query = grammar::encode(str_begin(word), word_end);
  for (int suffix = 0; suffix < context_len; ++suffix) {
    const int count = lookup(suffix, word_query, matches);
    for (int i = 0; i < count; ++i) {
      const auto& match = matches[i];
      const int match_len = grammar::unicode_length(word_query, match.length);
      const bool whole = suffix == 0 && match.length == word_query.size();
      const double penalty =
          context_len - suffix + match_len >= config.collocation_min_length ||
                  whole
              ? config.collocation_penalty
              : config.weak_collocation_penalty;
      result = (std::max)(result, scale_value(match.value) + penalty);
    }
  }
  if (is_rear && word_end == str_end(word) &&
      db.Lookup(word_query, "$", matches, sections) > 0) {
    result =
        (std::max)(result, scale_value(matches[0].value) + config.rear_penalty);
  }
  return result;
}

}  // namespace

double Octagram::Query(const string& context,
                       const string& word,
                       bool is_rear) {
  if (!db_ || context.empty() || word.empty() ||
      config_->collocation_max_length <= 1)
    return config_->non_collocation_penalty;
  const int n = SideLength(*config_);
  int length = 0;
  const auto encoded =
      grammar::encode(last_n_unicode(context, n, length), str_end(context));
  const char* current = str_begin(encoded);
  return ScoreWord(*config_, *db_, sections_, n, length, word, is_rear,
                   [&](int, const string& next, GramDb::Match* matches) {
                     const std::string_view suffix(current,
                                                   str_end(encoded) - current);
                     current = grammar::next_unicode(current);
                     return db_->Lookup(suffix, next, matches, sections_);
                   });
}

#if __has_include(<rime/gear/prepared_grammar.h>)
class Octagram::Cursor : public PreparedGrammar::Cursor {
 public:
  explicit Cursor(const Octagram& grammar)
      : grammar_(grammar),
        limit_(SideLength(*grammar.config_)),
        prefixes_(limit_) {}

  void SetContext(const string& context) override {
    const auto encoded = grammar::encode(
        last_n_unicode(context, limit_, length_), str_end(context));
    const char* current = str_begin(encoded);
    for (int i = 0; i < length_; ++i) {
      grammar_.db_->PreparePrefix({current, size_t(str_end(encoded) - current)},
                                  grammar_.sections_, prefixes_[i]);
      current = grammar::next_unicode(current);
    }
  }

  double Query(const string& word, bool is_rear) const override {
    return ScoreWord(*grammar_.config_, *grammar_.db_, grammar_.sections_,
                     limit_, length_, word, is_rear,
                     [&](int i, const string& next, GramDb::Match* matches) {
                       return prefixes_[i].Lookup(next, matches);
                     });
  }

 private:
  const Octagram& grammar_;
  const int limit_;
  int length_ = 0;
  vector<GramDb::Prefix> prefixes_;
};

the<PreparedGrammar::Cursor> Octagram::CreateCursor() const {
  if (!db_ || sections_.empty() || config_->collocation_max_length <= 1)
    return nullptr;
  return std::make_unique<Cursor>(*this);
}

// The committed or selected text is shared by a batch of candidate words.
class Octagram::Contextual final : public Octagram {
 public:
  using Octagram::Octagram;

  double Query(const string& context,
               const string& word,
               bool is_rear) override {
    if (context.empty() || word.empty())
      return config_->non_collocation_penalty;
    std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock())
      return Octagram::Query(context, word, is_rear);
    if (!cursor_)
      cursor_ = CreateCursor();
    if (!cursor_)
      return config_->non_collocation_penalty;
    int length;
    const char* start = last_n_unicode(context, SideLength(*config_), length);
    const std::string_view suffix(start, str_end(context) - start);
    if (preceding_ != suffix) {
      preceding_.clear();
      cursor_->SetContext(context);
      preceding_.assign(suffix);
    }
    return cursor_->Query(word, is_rear);
  }

 private:
  the<PreparedGrammar::Cursor> cursor_;
  string preceding_;
  std::mutex mutex_;
};
#endif

#if __has_include(<rime/gear/exact_collocation.h>)
bool Octagram::HasExactCollocationModel() const {
  return db_ && !sections_.empty() && config_->collocation_max_length > 1;
}

std::optional<double> Octagram::LookupExactCollocation(
    const string& context,
    const string& word) const {
  if (!db_ || context.empty() || word.empty())
    return std::nullopt;
  const int length_limit = (std::min)(grammar::kMaxEncodedUnicode,
                                      config_->collocation_max_length - 1);
  if (length_limit <= 0 ||
      utf8::distance(context.begin(), context.end()) > length_limit ||
      utf8::distance(word.begin(), word.end()) > length_limit)
    return std::nullopt;
  const int value = db_->LookupExact(
      grammar::encode(str_begin(context), str_end(context)),
      grammar::encode(str_begin(word), str_end(word)), sections_);
  if (value < 0)
    return std::nullopt;
  return scale_value(value) + config_->collocation_penalty;
}
#endif

OctagramComponent::OctagramComponent() {}

OctagramComponent::~OctagramComponent() {}

Octagram* OctagramComponent::Create(Config* config) {
  return new Octagram(config, this);
}

Octagram* OctagramComponent::CreateContextual(Config* config) {
  if (!config)
    return nullptr;
  auto list = config->GetList("grammar/contextual_sections");
  if (!list) {
    if (!config->IsNull("grammar/contextual_sections"))
      LOG(ERROR)
          << "grammar/contextual_sections must be a list of section names";
    return nullptr;
  }
  if (!list->size())
    return nullptr;
  vector<string> names;
  names.reserve(list->size());
  for (size_t i = 0; i < list->size(); ++i) {
    auto item = list->GetValueAt(i);
    string name;
    if (!item || !item->GetString(&name) || name.empty()) {
      LOG(ERROR) << "grammar/contextual_sections must contain nonempty names";
      return nullptr;
    }
    names.push_back(std::move(name));
  }
#if __has_include(<rime/gear/prepared_grammar.h>)
  auto grammar = std::make_unique<Octagram::Contextual>(config, this, &names);
#else
  auto grammar = std::make_unique<Octagram>(config, this, &names);
#endif
  return grammar->db_ ? grammar.release() : nullptr;
}

an<const GramDb> OctagramComponent::GetDb(const string& language) {
  std::lock_guard<std::mutex> lock(db_mutex_);
  if (auto found = db_by_language_.find(language);
      found != db_by_language_.end())
    if (auto db = found->second.lock())
      return db;

  for (auto it = db_by_language_.begin(); it != db_by_language_.end();) {
    if (it->second.expired())
      it = db_by_language_.erase(it);
    else
      ++it;
  }
  the<ResourceResolver> resolver(
      Service::instance().CreateResourceResolver(kModelResource));
  auto db = New<GramDb>(resolver->ResolvePath(language));
  if (!db->Load())
    return nullptr;
  db_by_language_.emplace(language, db);
  return db;
}

}  // namespace rime
