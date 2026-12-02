#include <atomic>
#include <thread>
#include <gtest/gtest.h>
#include <rime/config.h>
#include "gram_db.h"
#include "gram_encoding.h"
#include "octagram.h"

namespace rime {
namespace {

TEST(OctagramContextTest, ReusesOnlyTheSelectedContextWindow) {
  GramDb db(path{"octagram_context_test.dlm"});
  GramDb::Builder builder;
  GramDb::Source first;
  first.name = "history";
  first.weighted_entries = {{grammar::encode("茫的天涯"), 100},
                            {grammar::encode("忙的天涯"), 20},
                            {grammar::encode("的歌"), 50},
                            {grammar::encode("天涯$"), 1000}};
  ASSERT_TRUE(builder.Add(std::move(first)));
  GramDb::Source other;
  other.name = "other";
  other.constant_keys = {grammar::encode("茫的天涯"),
                         grammar::encode("大天涯")};
  other.constant_weight = 10000;
  ASSERT_TRUE(builder.Add(std::move(other)));
  ASSERT_TRUE(db.Build(builder));
  ASSERT_TRUE(db.Save());
  db.Close();

  {
    Config config;
    config.SetString("grammar/language", "octagram_context_test");
    config.SetInt("grammar/collocation_max_length", 3);
    config.SetInt("grammar/collocation_penalty", 0);
    config.SetInt("grammar/weak_collocation_penalty", -2);
    config.SetInt("grammar/rear_penalty", 0);
    auto sections = New<ConfigList>();
    sections->Append(New<ConfigValue>("history"));
    config.SetItem("grammar/contextual_sections", sections);
    OctagramComponent component;
    const vector<string> selected{"history"};
    Octagram direct(&config, &component, &selected);
    the<Octagram> contextual(component.CreateContextual(&config));
    ASSERT_TRUE(contextual);
    ASSERT_GT(direct.Query("苍茫的", "天涯", false),
              direct.Query("帮忙的", "天涯", false));
    ASSERT_GT(direct.Query("帮忙的", "天涯", true),
              direct.Query("帮忙的", "天涯", false));
    ASSERT_GT(direct.Query("大的", "歌词", false),
              direct.Query("大", "歌词", false));
    ASSERT_EQ(direct.Query("大", "天涯", false),
              direct.Query("大", "没有", false));

    const vector<string> contexts{"茫的", "苍茫的", "帮忙的", "大的",
                                  "大",   "",       "茫的"};
    const vector<string> words{"天涯", "歌词", "没有", ""};
    vector<double> expected;
    for (const auto& context : contexts)
      for (const auto& word : words)
        for (bool rear : {false, true})
          expected.push_back(direct.Query(context, word, rear));

    std::atomic<bool> matched{true};
    auto check = [&](size_t offset) {
      for (size_t n = 0; n < contexts.size() * 8; ++n) {
        const size_t row = (n + offset) % contexts.size();
        size_t i = row * words.size() * 2;
        for (const auto& word : words)
          for (bool rear : {false, true})
            if (contextual->Query(contexts[row], word, rear) != expected[i++])
              matched = false;
      }
    };
    std::thread other_reader(check, 2);
    check(0);
    other_reader.join();
    EXPECT_TRUE(matched);
  }
  db.Remove();
}

}  // namespace
}  // namespace rime
