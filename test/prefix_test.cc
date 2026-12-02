#include <gtest/gtest.h>
#include "gram_db.h"

namespace rime {
namespace {

TEST(GramDbPrefixTest, PreparedLookupsKeepLengthsAndSectionPriority) {
  GramDb db(path{"octagram_prefix_test.dlm"});
  GramDb::Builder builder;
  GramDb::Source weighted;
  weighted.weighted_entries = {{"abc", 9}, {"abcd", 16}, {"za", 4}};
  for (size_t length = 1; length <= 10; ++length)
    weighted.weighted_entries.emplace_back("p" + string(length, 'q'), 3);
  ASSERT_TRUE(builder.Add(std::move(weighted)));
  GramDb::Source constant;
  constant.name = "overrides";
  constant.constant_weight = 1;
  constant.constant_keys = {"abc", "abde", "z$"};
  ASSERT_TRUE(builder.Add(std::move(constant)));
  ASSERT_TRUE(db.Build(builder));
  GramDb::Prefix prefix;
  GramDb::Match direct[GramDb::kMaxResults], prepared[GramDb::kMaxResults];
  for (const GramDb::SectionList& selection :
       vector<GramDb::SectionList>{{0, 1}, {0}, {1}, {}, {0, 2}}) {
    for (const string context : {"ab", "p", "z", "missing", ""}) {
      db.PreparePrefix(context, selection, prefix);
      for (const string word : {"cd", "de", "a", "$", "qqqqqqqqqq", ""}) {
        const int count = db.Lookup(context, word, direct, selection);
        ASSERT_EQ(count, prefix.Lookup(word, prepared));
        for (int i = 0; i < count; ++i) {
          EXPECT_EQ(direct[i].length, prepared[i].length);
          EXPECT_EQ(direct[i].value, prepared[i].value);
        }
      }
    }
  }
  db.PreparePrefix("ab", db.all_sections(), prefix);
  ASSERT_EQ(2, prefix.Lookup("cd", prepared));
  EXPECT_EQ(1u, prepared[0].length);
  EXPECT_EQ(0, prepared[0].value);
  EXPECT_EQ(2u, prepared[1].length);
  EXPECT_GT(prepared[1].value, 0);
  db.Remove();
}

}  // namespace
}  // namespace rime
