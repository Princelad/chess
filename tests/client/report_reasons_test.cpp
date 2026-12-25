#include "report_reasons.h"

#include <chess/net/protocol.h>

#include <set>
#include <string>

#include <gtest/gtest.h>

namespace chess::client {
namespace {

TEST(ReportReasons, DefaultsAndBounds)
{
    using namespace report;
    ASSERT_GT(reasonCount(), 0);
    EXPECT_STREQ(reasonAt(0), "Suspected fair play");
    std::set<std::string> seen;
    for (int i = 0; i < reasonCount(); ++i) {
        const std::string reason = reasonAt(i);
        EXPECT_FALSE(reason.empty());
        EXPECT_LE(reason.size(), chess::net::MaxReportReasonLength);
        EXPECT_TRUE(seen.insert(reason).second) << reason;
    }
    EXPECT_EQ(seen.size(), static_cast<std::size_t>(reasonCount()));
}

TEST(ReportReasons, CyclingWrapsAndReasonAtNormalizes)
{
    using namespace report;
    int index = 0;
    for (int i = 1; i <= reasonCount(); ++i)
        index = nextReason(index);
    EXPECT_EQ(index, 0);
    EXPECT_EQ(nextReason(-1), 0);
    EXPECT_STREQ(reasonAt(reasonCount()), reasonAt(0));
    EXPECT_STREQ(reasonAt(-1), reasonAt(reasonCount() - 1));
}

} // namespace
} // namespace chess::client
