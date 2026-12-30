#include "kcd2s/transport/connection.hpp"

#include <iostream>
#include <utility>

#include "kcd2s/core/bits.hpp"
#include "kcd2s/core/seq.hpp"

namespace kcd2s::transport {

using core::BitReader;
using core::BitWriter;
using wire::Channel;

namespace {
bool is_reliable(DeliveryTier t) {
  return t == DeliveryTier::ReliableUnordered || t == DeliveryTier::ReliableOrdered;
}
}  // namespace

Connection::Connection(IDatagramLink* link) : link_(link) {
  for (int i = 0; i < 256; ++i)
    tier_[i] = DeliveryTier::Unreliable;
  // Defaults per the channel table.
  tier_[static_cast<std::uint8_t>(Channel::Control)] = DeliveryTier::ReliableOrdered;
  tier_[static_cast<std::uint8_t>(Channel::Snapshot)] = DeliveryTier::Unreliable;
  tier_[static_cast<std::uint8_t>(Channel::Events)] = DeliveryTier::ReliableOrdered;
  tier_[static_cast<std::uint8_t>(Channel::Upstream)] = DeliveryTier::Unreliable;
  tier_[static_cast<std::uint8_t>(Channel::Voice)] = DeliveryTier::UnreliableSequenced;
}

void Connection::set_channel_tier(std::uint8_t channel, DeliveryTier tier) {
  tier_[channel] = tier;
}
DeliveryTier Connection::channel_tier(std::uint8_t channel) const {
  return tier_[channel];
}

void Connection::queue(std::uint8_t channel, const std::uint8_t* data, std::size_t len) {
  if (len > kMaxMessageBytes) {
    ++oversized_;
    std::cerr << "a message of " << len << " bytes on channel " << unsigned(channel)
              << " was not sent: a message is at most " << kMaxMessageBytes << " bytes"
              << " (first byte " << unsigned(data ? data[0] : 0) << ")" << std::endl;
    return;
  }
  ChannelOut& co = out(channel);
  OutMsg m;
  m.seq = co.next_seq++;
  m.bytes.assign(data, data + len);
  if (is_reliable(tier_[channel])) {
    co.outstanding.push_back(std::move(m));
    ++co.outstanding_count;
  } else {
    co.pending.push_back(std::move(m));
  }
}

void Connection::flush(double now) {
  for (auto& cp : flush_packet_.channels) {
    flush_channel_pool_.push_back(std::move(cp.bytes));
  }
  flush_packet_.channels.clear();
  flush_packet_.protocolId = wire::kProtocolId;
  flush_packet_.peerSeq = 0;
  flush_packet_.ackSeq = 0;
  flush_packet_.ackBits = 0;
  flush_packet_.flags = 0;
  flush_mapping_.clear();
  const double rto = retransmit_timeout();

  for (auto& [ch, co] : out_) {
    const bool reliable = is_reliable(tier_[ch]);
    std::deque<OutMsg>& src = reliable ? co.outstanding : co.pending;
    if (src.empty())
      continue;

    // Unreliable: everything pending ships once. Reliable: only messages never sent, or whose last
    // send is at least one RTO old, are (re)transmitted this flush — a still-fresh unacked message
    // waits rather than riding every datagram.
    flush_due_.clear();
    if (flush_due_.capacity() < src.size())
      flush_due_.reserve(src.size());
    std::size_t payload_bytes = 2;
    for (auto& m : src) {
      if (m.acked)
        continue;
      if (!reliable || m.last_send < 0.0 || (now - m.last_send) >= rto) {
        const auto required = m.bytes.size() + 4;
        const bool own_budget = channel_budget_[ch] != 0;
        const std::size_t limit = own_budget ? channel_budget_[ch] : kMaxChannelPayloadBytes;
        const bool first = flush_due_.empty();
        if (payload_bytes + required > limit && (own_budget || !first))
          break;
        flush_due_.push_back(&m);
        payload_bytes += required;
      }
    }
    if (flush_due_.empty())
      continue;

    flush_writer_.clear();
    flush_writer_.write_bits(flush_due_.size(), 16);
    for (OutMsg* m : flush_due_) {
      flush_writer_.write_bits(m->seq, 16);
      flush_writer_.write_bits(m->bytes.size(), 16);
      if (!m->bytes.empty())
        flush_writer_.write_bytes(m->bytes.data(), m->bytes.size());
      SentKind& kind = sent_kinds_[sent_kind(ch, m->bytes)];
      if (m->last_send >= 0.0) {
        kind.resent_bytes += m->bytes.size() + 4;
      } else {
        kind.messages += 1;
        kind.bytes += m->bytes.size() + 4;
      }
      if (reliable) {
        flush_mapping_.emplace_back(ch, m->seq);
        ++reliable_sent_;  // every reliable copy written: first sends + retransmits
        if (m->last_send >= 0.0) {
          ++reliable_retransmits_;
        }
      }
      m->last_send = now;
    }
    wire::ChannelPayload cp;
    cp.channel = ch;
    if (!flush_channel_pool_.empty()) {
      cp.bytes = std::move(flush_channel_pool_.back());
      flush_channel_pool_.pop_back();
    }
    cp.bytes.assign(flush_writer_.bytes().begin(), flush_writer_.bytes().end());
    flush_packet_.channels.push_back(std::move(cp));

    if (!reliable) {
      // Selected unreliable messages ship once. Budget-deferred messages keep
      // their place rather than disappearing before they have been sent.
      for (std::size_t i = 0; i < flush_due_.size(); ++i)
        src.pop_front();
    }
  }

  const bool has_payload = !flush_packet_.channels.empty();
  if (!has_payload && !ack_pending_ && last_send_ >= 0.0 && now >= last_send_ &&
      now - last_send_ < kIdleKeepaliveSeconds) {
    return;
  }
  // Sequence/history are allocated only for actual sends. A header-only packet's peer may
  // stay quiet until its own keep-alive, so only payload-bearing packets measure RTT.
  const std::uint16_t seq = ack_.next_sequence();
  ack_.on_packet_sent(seq, now, has_payload);
  flush_packet_.peerSeq = seq;
  ack_.generate_ack(flush_packet_.ackSeq, flush_packet_.ackBits);
  if (ack_.has_received()) {
    flush_packet_.flags |= wire::kFlagAckValid;
  }
  if (flush_mapping_.empty()) {
    packet_msgs_.erase(seq);
  } else {
    packet_msgs_[seq] = flush_mapping_;
  }

  const std::vector<std::uint8_t> datagram = wire::write_packet(flush_packet_);
  link_->send(datagram.data(), datagram.size());
  last_send_ = now;
  ack_pending_ = false;
}

void Connection::resolve_acked_packet(std::uint16_t packet_seq) {
  auto it = packet_msgs_.find(packet_seq);
  if (it == packet_msgs_.end())
    return;
  for (const auto& [ch, msg_seq] : it->second) {
    ChannelOut& co = out(ch);
    if (co.outstanding.empty())
      continue;
    if (core::seq_greater(co.outstanding.front().seq, msg_seq))
      continue;
    const std::size_t offset = static_cast<std::uint16_t>(msg_seq - co.outstanding.front().seq);
    OutMsg* target = nullptr;
    if (offset < co.outstanding.size() && co.outstanding[offset].seq == msg_seq) {
      target = &co.outstanding[offset];
    } else {
      for (OutMsg& m : co.outstanding) {
        if (m.seq == msg_seq) {
          target = &m;
          break;
        }
      }
    }
    if (target && !target->acked) {
      target->acked = true;
      if (co.outstanding_count > 0)
        --co.outstanding_count;
      std::vector<std::uint8_t>().swap(target->bytes);
    }
    while (!co.outstanding.empty() && co.outstanding.front().acked)
      co.outstanding.pop_front();
  }
  packet_msgs_.erase(it);
}

void Connection::deliver_inbound(std::uint8_t channel, std::uint16_t seq,
                                 std::vector<std::uint8_t>&& bytes,
                                 std::vector<DeliveredMessage>& out_msgs) {
  const DeliveryTier t = tier_[channel];
  ChannelIn& ci = in(channel);

  switch (t) {
    case DeliveryTier::Unreliable:
      out_msgs.push_back(DeliveredMessage{channel, std::move(bytes)});
      break;

    case DeliveryTier::UnreliableSequenced:
      if (!ci.has_last || core::seq_greater(seq, ci.last)) {
        ci.has_last = true;
        ci.last = seq;
        out_msgs.push_back(DeliveredMessage{channel, std::move(bytes)});
      }
      break;

    case DeliveryTier::ReliableUnordered:
      if (!ci.seen.exists(seq)) {
        ci.seen.insert(seq, 1);
        out_msgs.push_back(DeliveredMessage{channel, std::move(bytes)});
      }
      break;

    case DeliveryTier::ReliableOrdered: {
      if (!ci.has_expected) {
        ci.has_expected = true;
        ci.expected = 0;  // outbound msg seqs start at 0
      }
      if (core::seq_greater(ci.expected, seq))
        break;  // already delivered (dup/old)
      if (seq == ci.expected) {
        out_msgs.push_back(DeliveredMessage{channel, std::move(bytes)});
        ci.expected = static_cast<std::uint16_t>(ci.expected + 1);
        // Drain any buffered successors now in order.
        auto next = ci.reorder.find(ci.expected);
        while (next != ci.reorder.end()) {
          out_msgs.push_back(DeliveredMessage{channel, std::move(next->second)});
          ci.reorder.erase(next);
          ci.expected = static_cast<std::uint16_t>(ci.expected + 1);
          next = ci.reorder.find(ci.expected);
        }
      } else {
        ci.reorder.emplace(seq, std::move(bytes));  // out of order: hold
      }
      break;
    }
  }
}

std::vector<DeliveredMessage> Connection::receive(double now) {
  std::vector<DeliveredMessage> delivered;
  Datagram raw;
  while (link_->recv(raw)) {
    last_recv_ = now;  // any inbound datagram is proof of life (keep-alive)
    wire::Packet p;
    if (!wire::read_packet(raw, p))
      continue;  // malformed
    if (p.protocolId != wire::kProtocolId)
      continue;  // protocol gate

    const bool is_new = ack_.on_packet_received(p.peerSeq);
    // ACK payload-bearing packets, including duplicates whose earlier ACK may have been lost.
    // Header-only ACKs/keep-alives refresh liveness and receipt history without starting ping-pong.
    if (!p.channels.empty()) {
      ack_pending_ = true;
    }
    if (p.flags & wire::kFlagAckValid) {
      for (std::uint16_t s : ack_.on_ack_received(p.ackSeq, p.ackBits, now))
        resolve_acked_packet(s);
    }
    if (!is_new)
      continue;  // duplicate datagram: acks handled, skip message delivery

    for (auto& cp : p.channels) {
      BitReader r(cp.bytes);
      const std::uint64_t count = r.read_bits(16);
      if (r.overrun())
        continue;
      for (std::uint64_t i = 0; i < count; ++i) {
        const std::uint16_t mseq = static_cast<std::uint16_t>(r.read_bits(16));
        const std::uint64_t len = r.read_bits(16);
        if (r.overrun())
          break;
        if (len * 8 > r.bits_remaining())
          break;
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(len));
        r.read_byte_run(bytes.data(), bytes.size());
        if (r.overrun())
          break;
        deliver_inbound(cp.channel, mseq, std::move(bytes), delivered);
      }
    }
  }
  return delivered;
}

std::size_t Connection::outstanding_reliable() const {
  std::size_t n = 0;
  for (const auto& [ch, co] : out_)
    n += co.outstanding_count;
  return n;
}

}  // namespace kcd2s::transport
