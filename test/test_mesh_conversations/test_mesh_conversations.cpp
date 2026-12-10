#include <unity.h>

#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "conversations.h"

using namespace roro::mesh;

void setUp() {}
void tearDown() {}

struct FakeCard : CardSink {
    std::vector<std::pair<std::string, std::string>> lines;
    void append(const std::string& path, const std::string& line) override { lines.emplace_back(path, line); }
};

static ChannelSpec hashtag(const char* name) {
    ChannelSpec c;
    TEST_ASSERT_TRUE(hashtagChannel(name, c));
    return c;
}

static ChannelMessage on(size_t channel, const char* text, uint32_t utc = 1000) {
    ChannelMessage m;
    m.channel = static_cast<uint8_t>(channel);
    m.senderTimestamp = m.heardUtc = utc;
    m.text = text;
    return m;
}

static DirectMessage from(uint8_t first, const char* name, const char* text) {
    DirectMessage d;
    d.node.bytes[0] = first;
    d.nodeName = name;
    d.senderTimestamp = d.heardUtc = 1000;
    d.text = text;
    return d;
}

void test_a_channel_message_is_kept_written_unread_and_told() {
    FakeCard card;
    Conversations c(card);
    c.setChannels({publicChannel(), hashtag("#roro")});
    TEST_ASSERT_EQUAL_STRING("#roro: bob: hi", c.heard(on(1, "bob: hi")).c_str());
    TEST_ASSERT_EQUAL(1, (int)c.history().of(1).size());
    TEST_ASSERT_EQUAL(1, c.unread(1));
    TEST_ASSERT_EQUAL(1, c.totalUnread());
    TEST_ASSERT_EQUAL(1, (int)card.lines.size());
    TEST_ASSERT_EQUAL_STRING(channelPath(hashtag("#roro")).c_str(), card.lines[0].first.c_str());
    TEST_ASSERT_EQUAL_STRING(formatMessageLine(on(1, "bob: hi")).c_str(), card.lines[0].second.c_str());
}

void test_the_channel_open_has_nothing_unread_and_tells_nothing() {
    FakeCard card;
    Conversations c(card);
    c.setChannels({publicChannel(), hashtag("#roro")});
    c.heard(on(1, "one"));
    TEST_ASSERT_TRUE(c.viewing(1));  // its unread count went to 0
    TEST_ASSERT_EQUAL_STRING("", c.heard(on(1, "two")).c_str());
    TEST_ASSERT_EQUAL(0, c.unread(1));
    TEST_ASSERT_FALSE(c.viewing(-1));
    TEST_ASSERT_FALSE(c.heard(on(1, "three")).empty());
}

// The open channel is kept by name: the Companion Service can change the list under the App.
void test_the_open_channel_stays_open_when_the_list_changes() {
    FakeCard card;
    Conversations c(card);
    c.setChannels({publicChannel(), hashtag("#a"), hashtag("#b")});
    c.viewing(2);
    c.setChannels({publicChannel(), hashtag("#b")});
    TEST_ASSERT_EQUAL_STRING("", c.heard(on(1, "x")).c_str());
    TEST_ASSERT_EQUAL(0, c.unread(1));
}

void test_removing_a_channel_keeps_the_others_messages_and_unread() {
    FakeCard card;
    Conversations c(card);
    c.setChannels({publicChannel(), hashtag("#a"), hashtag("#b")});
    c.heard(on(0, "p"));
    c.heard(on(1, "a"));
    c.heard(on(2, "b1"));
    c.heard(on(2, "b2"));
    c.setChannels({publicChannel(), hashtag("#b"), hashtag("#c")});
    TEST_ASSERT_EQUAL(1, (int)c.history().of(0).size());
    TEST_ASSERT_EQUAL(2, (int)c.history().of(1).size());
    TEST_ASSERT_EQUAL_STRING("b2", c.history().of(1).back().text.c_str());
    TEST_ASSERT_EQUAL(1, c.history().of(1).back().channel);
    TEST_ASSERT_EQUAL(0, (int)c.history().of(2).size());
    TEST_ASSERT_EQUAL(2, c.unread(1));
    TEST_ASSERT_EQUAL(3, c.totalUnread());  // #a's one went with it
}

void test_a_room_post_reads_author_colon_text() {
    FakeCard card;
    Conversations c(card);
    DirectMessage d = from(0x43, "The Room", "hello all");
    d.roomPost = true;
    TEST_ASSERT_EQUAL_STRING("The Room (private): hello all", c.heard(d, "alice").c_str());
    const DirectHistory::Thread* t = c.direct().find(d.node);
    TEST_ASSERT_NOT_NULL(t);
    TEST_ASSERT_EQUAL_STRING("alice: hello all", t->messages.back().text.c_str());
    TEST_ASSERT_EQUAL(1, t->unread);
    TEST_ASSERT_EQUAL_STRING(directPath(d.node).c_str(), card.lines[0].first.c_str());
}

void test_the_conversation_open_has_nothing_unread() {
    FakeCard card;
    Conversations c(card);
    DirectMessage d = from(0x43, "bob", "one");
    c.heard(d, "");
    TEST_ASSERT_TRUE(c.viewingDirect(&d.node));
    TEST_ASSERT_EQUAL_STRING("", c.heard(from(0x43, "bob", "two"), "").c_str());
    TEST_ASSERT_EQUAL(0, c.totalUnread());
    c.viewingDirect(nullptr);
    TEST_ASSERT_EQUAL_STRING("bob (private): three", c.heard(from(0x43, "bob", "three"), "").c_str());
}

// What the phone's app is told of a channel message sent from the device itself: the message as kept.
void test_an_own_channel_message_comes_back_as_kept() {
    FakeCard card;
    Conversations c(card);
    c.setChannels({publicChannel()});
    ChannelMessage m = c.sentChannel(0, 8, "roro9: hi all", 1000);
    TEST_ASSERT_TRUE(m.own);
    TEST_ASSERT_EQUAL(0, m.channel);
    TEST_ASSERT_EQUAL(8, m.id);
    TEST_ASSERT_EQUAL_STRING("roro9: hi all", m.text.c_str());
    TEST_ASSERT_EQUAL(1000, m.senderTimestamp);
}

void test_a_send_update_writes_a_status_line_to_its_file() {
    FakeCard card;
    Conversations c(card);
    c.setChannels({publicChannel()});
    PublicKey node{{0x43, 0xb6}};
    c.sentDirect(node, "bob", 7, "hi bob", 1000);
    c.sentChannel(0, 8, "me: hi all", 1000);
    TEST_ASSERT_EQUAL((int)MessageState::Sending, (int)c.direct().find(node)->messages.back().state);
    TEST_ASSERT_TRUE(c.update({7, SendState::Delivered, 0}, 1005));
    TEST_ASSERT_TRUE(c.update({8, SendState::Repeated, 0}, 1006));
    TEST_ASSERT_FALSE(c.update({9, SendState::Failed, 0}, 1007));  // not one of ours any more
    TEST_ASSERT_EQUAL(4, (int)card.lines.size());
    TEST_ASSERT_EQUAL_STRING(directPath(node).c_str(), card.lines[2].first.c_str());
    TEST_ASSERT_EQUAL_STRING(formatStatusLine(c.direct().find(node)->messages.back(), 1005).c_str(), card.lines[2].second.c_str());
    TEST_ASSERT_EQUAL_STRING(channelPath(publicChannel()).c_str(), card.lines[3].first.c_str());
    TEST_ASSERT_EQUAL((int)MessageState::Repeated, (int)c.history().of(0).back().state);
}

// The channels' messages are read back at each start; the private conversations once a boot (MeshService).
void test_stopping_forgets_the_channels_and_keeps_the_conversations() {
    FakeCard card;
    Conversations c(card);
    c.setChannels({publicChannel()});
    c.heard(on(0, "p"));
    c.heard(from(0x43, "bob", "hi"), "");
    c.stop();
    TEST_ASSERT_EQUAL(0, (int)c.channels().size());
    TEST_ASSERT_EQUAL(0, (int)c.history().channels());
    TEST_ASSERT_EQUAL(1, (int)c.direct().threads().size());
    TEST_ASSERT_EQUAL(1, c.totalUnread());
    c.setChannels({publicChannel()});
    TEST_ASSERT_EQUAL(0, (int)c.history().of(0).size());
}

void test_the_card_comes_back_by_channel_name() {
    FakeCard card;
    Conversations c(card);
    c.setChannels({publicChannel(), hashtag("#b")});
    RestoredList back(3);
    back[0].channel = "#b";
    back[0].message = on(5, "old on b", 500);  // its index on the card's list doesn't matter
    back[1].channel = "#gone";
    back[1].message = on(1, "lost", 501);
    back[2].node.bytes[0] = 0x43;
    back[2].nodeName = "bob";
    back[2].message = on(0, "old dm", 502);
    TEST_ASSERT_EQUAL(2, (int)c.restore(back));
    TEST_ASSERT_EQUAL_STRING("old on b", c.history().of(1).back().text.c_str());
    TEST_ASSERT_EQUAL(1, (int)c.direct().threads().size());
    TEST_ASSERT_EQUAL(0, c.totalUnread());  // read back, not unread
    TEST_ASSERT_TRUE(card.lines.empty());  // nothing written again
}

// 2026-12-10: a repeater's CLI exchanges filled its conversation, and the mesh's start, reading every file whole,
// ran out of memory with Bluetooth on. What is read back is cut to the caps, the newest kept, as each file is.
void test_what_is_read_back_is_cut_to_the_caps() {
    RestoredList back;
    for (uint32_t i = 0; i < 6; ++i) {
        Restored r;
        r.channel = "#b";
        r.message = on(1, std::string(10, static_cast<char>('a' + i)).c_str(), 600 - i * 10);  // heard newest first, as files come
        back.push_back(r);
        Restored d;
        d.node.bytes[0] = 0x43;
        d.message = on(0, std::string(4, static_cast<char>('k' + i)).c_str(), 601 - i * 10);
        back.push_back(d);
    }
    keepNewest(back, 25, 8);  // two channel messages of 10 and two private ones of 4
    TEST_ASSERT_EQUAL(4, (int)back.size());
    TEST_ASSERT_EQUAL(590, back[0].message.heardUtc);  // oldest first
    TEST_ASSERT_EQUAL_STRING("bbbbbbbbbb", back[0].message.text.c_str());
    TEST_ASSERT_EQUAL_STRING("llll", back[1].message.text.c_str());
    TEST_ASSERT_EQUAL_STRING("aaaaaaaaaa", back[2].message.text.c_str());
    TEST_ASSERT_EQUAL_STRING("kkkk", back[3].message.text.c_str());
    RestoredList none;
    keepNewest(none, 25, 8);
    TEST_ASSERT_EQUAL(0, (int)none.size());
}

// M7, Q427: a command sent from the phone's app, and the node's reply, in that node's conversation.
void test_a_command_and_its_reply_are_kept_written_and_not_unread() {
    FakeCard card;
    Conversations c(card);
    DirectMessage reply = from(9, "Hill", "v1.18.0 (Build: 15 Oct 2026)");
    c.commandSent(reply.node, "Hill", "ver", 1000);
    reply.txtType = 1;
    c.commandReply(reply);
    const DirectHistory::Thread* t = c.direct().find(reply.node);
    TEST_ASSERT_NOT_NULL(t);
    TEST_ASSERT_EQUAL(2, (int)t->messages.size());
    TEST_ASSERT_TRUE(t->messages[0].own);
    TEST_ASSERT_EQUAL_STRING("$ ver", t->messages[0].text.c_str());
    TEST_ASSERT_EQUAL((int)MessageState::Sent, (int)t->messages[0].state);
    TEST_ASSERT_FALSE(t->messages[1].own);
    TEST_ASSERT_EQUAL_STRING("v1.18.0 (Build: 15 Oct 2026)", t->messages[1].text.c_str());
    TEST_ASSERT_EQUAL(0, t->unread);
    TEST_ASSERT_EQUAL(0, c.totalUnread());
    TEST_ASSERT_EQUAL(2, (int)card.lines.size());
    for (const auto& line : card.lines) TEST_ASSERT_EQUAL_STRING(directPath(reply.node).c_str(), line.first.c_str());
    // Read back as written: the command the device's own, sent; the reply the node's.
    ChannelMessage back;
    TEST_ASSERT_TRUE(parseMessageLine(card.lines[0].second, 0, back));
    TEST_ASSERT_TRUE(back.own);
    TEST_ASSERT_EQUAL_STRING("$ ver", back.text.c_str());
    TEST_ASSERT_EQUAL((int)MessageState::Sent, (int)back.state);
    TEST_ASSERT_TRUE(parseMessageLine(card.lines[1].second, 0, back));
    TEST_ASSERT_FALSE(back.own);
    // A send update never reaches the command: its id is no message's.
    TEST_ASSERT_FALSE(c.update({1, SendState::Failed, 0}, 1001));
    TEST_ASSERT_EQUAL((int)MessageState::Sent, (int)c.direct().find(reply.node)->messages[0].state);
}

void test_a_direct_file_name_is_read_back_as_it_is_made() {
    PublicKey node{{0x43, 0xb6, 0xef, 0x3e, 0x99}};
    TEST_ASSERT_EQUAL_STRING("43b6ef3e", directFilePrefix(directFileName(node)).c_str());
    TEST_ASSERT_EQUAL_STRING("", directFilePrefix("public-11.log").c_str());
    TEST_ASSERT_EQUAL_STRING("", directFilePrefix("dm-43b6ef3e.txt").c_str());
    TEST_ASSERT_EQUAL_STRING("", directFilePrefix("dm-43B6EF3E.log").c_str());
    TEST_ASSERT_EQUAL_STRING("", directFilePrefix("nodes.log").c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_channel_message_is_kept_written_unread_and_told);
    RUN_TEST(test_the_channel_open_has_nothing_unread_and_tells_nothing);
    RUN_TEST(test_the_open_channel_stays_open_when_the_list_changes);
    RUN_TEST(test_removing_a_channel_keeps_the_others_messages_and_unread);
    RUN_TEST(test_a_room_post_reads_author_colon_text);
    RUN_TEST(test_the_conversation_open_has_nothing_unread);
    RUN_TEST(test_an_own_channel_message_comes_back_as_kept);
    RUN_TEST(test_a_send_update_writes_a_status_line_to_its_file);
    RUN_TEST(test_stopping_forgets_the_channels_and_keeps_the_conversations);
    RUN_TEST(test_the_card_comes_back_by_channel_name);
    RUN_TEST(test_what_is_read_back_is_cut_to_the_caps);
    RUN_TEST(test_a_command_and_its_reply_are_kept_written_and_not_unread);
    RUN_TEST(test_a_direct_file_name_is_read_back_as_it_is_made);
    return UNITY_END();
}
