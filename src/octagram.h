#ifndef RIME_OCTAGRAM_H_
#define RIME_OCTAGRAM_H_

#include <mutex>
#include <rime/common.h>
#include <rime/component.h>
#include <rime/gear/grammar.h>

#if __has_include(<rime/gear/exact_collocation.h>)
#include <rime/gear/exact_collocation.h>
#endif
#if __has_include(<rime/gear/prepared_grammar.h>)
#include <rime/gear/prepared_grammar.h>
#endif

namespace rime {

class Config;
class GramDb;
struct GrammarConfig;
class OctagramComponent;

#if __has_include(<rime/gear/exact_collocation.h>)
using OctagramGrammar = ExactCollocationGrammar;
#else
using OctagramGrammar = Grammar;
#endif

#if __has_include(<rime/gear/prepared_grammar.h>)
class Octagram : public OctagramGrammar, public PreparedGrammar {
#else
class Octagram : public OctagramGrammar {
#endif
 public:
  Octagram(Config* config,
           OctagramComponent* component,
           const vector<string>* sections = nullptr);
  virtual ~Octagram();
  double Query(const string& context,
               const string& word,
               bool is_rear) override;
#if __has_include(<rime/gear/prepared_grammar.h>)
  the<PreparedGrammar::Cursor> CreateCursor() const override;
#endif
#if __has_include(<rime/gear/exact_collocation.h>)
  std::optional<double> LookupExactCollocation(
      const string& context,
      const string& word) const override;
  bool HasExactCollocationModel() const override;
#endif

 private:
  class Cursor;
  class Contextual;
  friend class OctagramComponent;
  the<GrammarConfig> config_;
  an<const GramDb> db_;
  vector<size_t> sections_;
};

class OctagramComponent : public Grammar::Component {
 public:
  OctagramComponent();
  virtual ~OctagramComponent();

  Octagram* Create(Config* config) override;
  Octagram* CreateContextual(Config* config) override;

  an<const GramDb> GetDb(const string& language);

 private:
  std::mutex db_mutex_;
  map<string, weak<const GramDb>> db_by_language_;
};

}  // namespace rime

#endif  // RIME_OCTAGRAM_H_
