// SPDX-License-Identifier: Apache-2.0
// Encrypted, authenticated sessions over any Transport (ADR-0028, ADR-0467).
//
// The handshake is Noise_NX_25519_ChaChaPoly_BLAKE2b (Noise Protocol Framework rev 34) run by
// noise-c, the reference implementation; VICTUS does not define its own key agreement:
//   C -> S  0xA1 "VSEC" version  noise message 1 (-> e)
//   S -> C  0xA2                 noise message 2 (<- e, ee, s, es), empty payload
// The prologue "VICTUS-SECURE-2" binds the version. After message 2 the client knows the server
// holds the static key it presented (and refuses it if it is not the pinned one); Split gives
// one CipherState per direction.
//
// Data packets: 0xA3 counter(u64 LE) ciphertext(kind byte + payload) mac(16), additional data =
// the 9-byte header and the channel byte.
// - Reliable channel: the Noise transport CipherStates with their own in-order nonces; a packet
//   must carry exactly the next counter (replays and gaps are refused).
// - Unreliable channel: packets may be lost or reordered, which Noise CipherStates do not allow,
//   so each side picks a random 32-byte key for its unreliable packets and sends it in its first
//   reliable message (auth / accept), i.e. inside the Noise channel. Unreliable packets carry an
//   explicit nonce (Noise spec section 11.4) checked against a 64-packet replay window.
// Then: C -> S data{auth, client unreliable key, password}
//       S -> C data{accept, server unreliable key} | data{reject, reason} + disconnect
#include "victus/net/net.hpp"

#include "victus/core/log.hpp"
#include "victus/core/os_random.hpp"

#include <monocypher.h>
#include <noise/protocol.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <unordered_map>

#if !defined(_WIN32)
#    include <sys/stat.h>
#endif

namespace victus::net {

Status random_bytes(std::span<std::uint8_t> out) { return os_random_bytes(out); }

Key public_key_of(const Key& secret) {
    Key pub{};
    crypto_x25519_public_key(pub.data(), secret.data());
    return pub;
}

Result<KeyPair> generate_key_pair() {
    KeyPair kp;
    if (auto st = random_bytes(kp.secret); !st) return std::move(st).error();
    kp.public_key = public_key_of(kp.secret);
    return kp;
}

std::string key_to_hex(const Key& key) {
    static const char* kDigits = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (const auto b : key) {
        out.push_back(kDigits[b >> 4]);
        out.push_back(kDigits[b & 15]);
    }
    return out;
}

Result<Key> key_from_hex(std::string_view hex) {
    while (!hex.empty() && (hex.back() == '\n' || hex.back() == '\r' || hex.back() == ' ')) hex.remove_suffix(1);
    if (hex.size() != 64) return make_error(ErrorCode::InvalidArgument, "a key is 64 hexadecimal characters");
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    Key k{};
    for (std::size_t i = 0; i < 32; ++i) {
        const int hi = nibble(hex[2 * i]), lo = nibble(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) return make_error(ErrorCode::InvalidArgument, "a key is 64 hexadecimal characters");
        k[i] = static_cast<std::uint8_t>(hi << 4 | lo);
    }
    return k;
}

Result<KeyPair> load_or_create_key(const std::filesystem::path& path) {
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) {
        std::ifstream in(path, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        auto k = key_from_hex(text);
        crypto_wipe(text.data(), text.size());
        if (!k) return make_error(ErrorCode::InvalidArgument, path.string() + ": " + k.error().message);
        return KeyPair{*k, public_key_of(*k)};
    }
    auto kp = generate_key_pair();
    if (!kp) return kp;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out) return make_error(ErrorCode::IoError, "cannot write " + path.string());
#if !defined(_WIN32)
        ::chmod(path.string().c_str(), S_IRUSR | S_IWUSR);
#endif
        out << key_to_hex(kp->secret) << '\n';
        if (!out) return make_error(ErrorCode::IoError, "cannot write " + path.string());
    }
    return kp;
}

namespace {

constexpr std::uint8_t kClientHello = 0xA1;
constexpr std::uint8_t kServerHello = 0xA2;
constexpr std::uint8_t kData = 0xA3;
constexpr std::uint8_t kVersion = 2; // 1 was the pre-Noise handshake (ADR-0028)
constexpr char kProtocol[] = "Noise_NX_25519_ChaChaPoly_BLAKE2b";
constexpr char kPrologue[] = "VICTUS-SECURE-2";
constexpr std::size_t kHelloPrefix = 1 + 4 + 1;
constexpr std::size_t kNoiseMessage1 = 32;           // e
constexpr std::size_t kNoiseMessage2 = 32 + 48 + 16; // e, encrypted s, empty payload tag
constexpr std::size_t kHeader = 1 + 8;
constexpr std::size_t kMac = 16;
// Encrypted payload kinds.
constexpr std::uint8_t kApp = 0, kAuth = 1, kAccept = 2, kReject = 3;
constexpr std::size_t kMaxPassword = 256;
static_assert(kSecureOverhead == kHeader + 1 + kMac);

void put_u64(std::uint8_t* p, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}
std::uint64_t get_u64(const std::uint8_t* p) {
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(p[i]) << (8 * i);
    return v;
}

struct HandshakeDeleter {
    void operator()(NoiseHandshakeState* s) const noexcept { noise_handshakestate_free(s); } // wipes its keys
};
struct CipherDeleter {
    void operator()(NoiseCipherState* s) const noexcept { noise_cipherstate_free(s); }
};
using Handshake = std::unique_ptr<NoiseHandshakeState, HandshakeDeleter>;
using Cipher = std::unique_ptr<NoiseCipherState, CipherDeleter>;

Cipher new_cipher() {
    NoiseCipherState* c = nullptr;
    if (noise_cipherstate_new_by_id(&c, NOISE_CIPHER_CHACHAPOLY) != NOISE_ERROR_NONE) return {};
    return Cipher(c);
}

std::string noise_error(std::string_view what, int err) {
    char buf[96];
    noise_strerror(err, buf, sizeof buf);
    return std::string(what) + ": " + buf;
}

class SecureTransport final : public Transport {
public:
    SecureTransport(std::unique_ptr<Transport> inner, SecureOptions o) : inner_(std::move(inner)), o_(std::move(o)) {
        (void)noise_init();
    }
    ~SecureTransport() override {
        for (auto& [id, p] : peers_) p.wipe();
        if (o_.server_secret) crypto_wipe(o_.server_secret->data(), 32);
        crypto_wipe(o_.password.data(), o_.password.size());
    }

    Result<PeerId> connect(std::string_view host, std::uint16_t port) override {
        if (o_.server_secret) return make_error(ErrorCode::InvalidArgument, "a server transport cannot connect");
        auto id = inner_->connect(host, port);
        if (id) {
            Peer& p = peers_[*id];
            p.state = State::Connecting; // the inner transport times out connects itself
        }
        return id;
    }

    void send(PeerId peer, Channel channel, std::span<const std::uint8_t> data) override {
        const auto it = peers_.find(peer);
        if (it == peers_.end() || it->second.state != State::Open) return; // not (yet) an open session
        seal(peer, it->second, channel, kApp, data);
    }

    void disconnect(PeerId peer) override {
        if (const auto it = peers_.find(peer); it != peers_.end()) {
            it->second.wipe();
            peers_.erase(it);
        }
        inner_->disconnect(peer);
    }

    void poll(double now, std::vector<TransportEvent>& out) override {
        now_ = now;
        scratch_.clear();
        inner_->poll(now, scratch_);
        for (auto& ev : scratch_) handle(ev, out);
        // Handshakes that do not finish in time are abandoned.
        for (auto it = peers_.begin(); it != peers_.end();) {
            Peer& p = it->second;
            if (p.state != State::Open && p.started >= 0 && now - p.started > o_.handshake_timeout) {
                const PeerId id = it->first;
                VICTUS_LOG_WARN("net", "secure handshake with peer {} timed out", id);
                const bool client = !o_.server_secret;
                p.wipe();
                it = peers_.erase(it);
                inner_->disconnect(id);
                if (client) out.push_back({TransportEvent::Type::Disconnected, id, Channel::Reliable, {}, "secure handshake timed out"});
                continue;
            }
            ++it;
        }
    }

    PeerStats stats(PeerId peer) const override {
        PeerStats s = inner_->stats(peer);
        if (const auto it = peers_.find(peer); it != peers_.end()) {
            s.encrypted = it->second.state == State::Open;
            if (!o_.server_secret && it->second.has_remote_static) s.remote_key = key_to_hex(it->second.remote_static);
            s.packets_rejected = it->second.rejected;
        }
        return s;
    }
    std::string_view name() const override { return inner_->name(); }
    std::size_t max_payload() const override {
        const std::size_t m = std::min<std::size_t>(inner_->max_payload(), NOISE_MAX_PAYLOAD_LEN);
        return m > kSecureOverhead ? m - kSecureOverhead : 0;
    }
    bool encrypted() const override { return true; }

private:
    enum class State : std::uint8_t {
        Connecting,     // client: transport connecting
        AwaitServer,    // client: hello sent
        AwaitAccept,    // client: auth sent
        AwaitHello,     // server: waiting for the client hello
        AwaitAuth,      // server: keys agreed, waiting for the auth message
        Open,
    };
    static constexpr std::size_t kR = static_cast<std::size_t>(Channel::Reliable);
    static constexpr std::size_t kU = static_cast<std::size_t>(Channel::Unreliable);
    struct Peer {
        State state{State::AwaitHello};
        double started{-1};
        Handshake hs;
        Cipher send_r, recv_r; // Noise transport CipherStates (reliable channel)
        Cipher send_u, recv_u; // explicit-nonce ChaChaPoly (unreliable channel)
        Key send_u_key{}, recv_u_key{};
        bool has_recv_u{false};
        Key remote_static{};
        bool has_remote_static{false};
        std::uint64_t send_counter[2]{0, 0};
        std::uint64_t recv_next{0};    // reliable: the only counter accepted next
        std::uint64_t recv_max{0};     // unreliable: newest counter seen
        bool recv_any{false};
        std::uint64_t window{0};       // unreliable: bit i = counter recv_max - i was seen
        std::uint64_t rejected{0};
        void wipe() {
            hs.reset();
            send_r.reset();
            recv_r.reset();
            send_u.reset();
            recv_u.reset();
            crypto_wipe(send_u_key.data(), 32);
            crypto_wipe(recv_u_key.data(), 32);
            has_recv_u = false;
        }
    };

    static void ad_for(std::uint8_t ad[kHeader + 1], const std::uint8_t* header, Channel ch) {
        std::memcpy(ad, header, kHeader);
        ad[kHeader] = static_cast<std::uint8_t>(ch);
    }

    void seal(PeerId id, Peer& p, Channel ch, std::uint8_t kind, std::span<const std::uint8_t> data) {
        if (data.size() > max_payload()) {
            VICTUS_LOG_WARN("net", "dropping {}-byte packet (limit {})", data.size(), max_payload());
            return;
        }
        NoiseCipherState* cs = ch == Channel::Reliable ? p.send_r.get() : p.send_u.get();
        if (!cs || !noise_cipherstate_has_key(cs)) return; // a channel without keys never sends plaintext
        const auto c = static_cast<std::size_t>(ch);
        const std::uint64_t counter = p.send_counter[c];
        std::vector<std::uint8_t> pkt(kHeader + 1 + data.size() + kMac);
        pkt[0] = kData;
        put_u64(pkt.data() + 1, counter);
        pkt[kHeader] = kind;
        if (!data.empty()) std::memcpy(pkt.data() + kHeader + 1, data.data(), data.size());
        std::uint8_t ad[kHeader + 1];
        ad_for(ad, pkt.data(), ch);
        NoiseBuffer buf;
        noise_buffer_set_inout(buf, pkt.data() + kHeader, 1 + data.size(), pkt.size() - kHeader);
        // Both CipherStates count from 0 like send_counter, so the nonce on the wire is the one used.
        const int err = noise_cipherstate_encrypt_with_ad(cs, ad, sizeof ad, &buf);
        if (err != NOISE_ERROR_NONE) {
            crypto_wipe(pkt.data(), pkt.size());
            VICTUS_LOG_ERROR("net", "{}", noise_error("secure session cannot encrypt", err));
            return;
        }
        ++p.send_counter[c];
        inner_->send(id, ch, pkt);
    }

    // Decrypts a data packet; false for forgeries, corruption and replays.
    bool open(Peer& p, Channel ch, const std::vector<std::uint8_t>& pkt, std::vector<std::uint8_t>& plain) {
        if (pkt.size() < kSecureOverhead || pkt[0] != kData) return false;
        const std::uint64_t counter = get_u64(pkt.data() + 1);
        NoiseCipherState* cs = nullptr;
        if (ch == Channel::Reliable) {
            if (!p.recv_r || counter != p.recv_next) return false; // ordered and lossless: exactly the next
            cs = p.recv_r.get();
        } else {
            if (!p.has_recv_u || !p.recv_u) return false;
            if (p.recv_any && counter <= p.recv_max) {
                const std::uint64_t age = p.recv_max - counter;
                if (age >= 64 || ((p.window >> age) & 1u)) return false;
            }
            cs = p.recv_u.get();
            // Explicit nonce: a fresh key schedule per packet, so reordering is allowed.
            if (noise_cipherstate_init_key(cs, p.recv_u_key.data(), 32) != NOISE_ERROR_NONE ||
                noise_cipherstate_set_nonce(cs, counter) != NOISE_ERROR_NONE)
                return false;
        }
        std::uint8_t ad[kHeader + 1];
        ad_for(ad, pkt.data(), ch);
        plain.assign(pkt.begin() + kHeader, pkt.end());
        NoiseBuffer buf;
        noise_buffer_set_inout(buf, plain.data(), plain.size(), plain.size());
        if (noise_cipherstate_decrypt_with_ad(cs, ad, sizeof ad, &buf) != NOISE_ERROR_NONE) {
            crypto_wipe(plain.data(), plain.size());
            plain.clear();
            return false;
        }
        plain.resize(buf.size);
        // Authentic: advance the replay state.
        if (ch == Channel::Reliable) {
            ++p.recv_next;
        } else if (!p.recv_any || counter > p.recv_max) {
            const std::uint64_t shift = p.recv_any ? counter - p.recv_max : 0;
            p.window = shift >= 64 ? 0 : p.window << shift;
            p.window |= 1u;
            p.recv_max = counter;
            p.recv_any = true;
        } else {
            p.window |= std::uint64_t{1} << (p.recv_max - counter);
        }
        return !plain.empty();
    }

    // A Noise NX handshake state for our role, with the prologue and (servers) the static key.
    std::string start_handshake(Peer& p) {
        const bool server = o_.server_secret.has_value();
        NoiseHandshakeState* hs = nullptr;
        int err = noise_handshakestate_new_by_name(&hs, kProtocol, server ? NOISE_ROLE_RESPONDER : NOISE_ROLE_INITIATOR);
        if (err != NOISE_ERROR_NONE) return noise_error("cannot start the secure handshake", err);
        p.hs.reset(hs);
        err = noise_handshakestate_set_prologue(hs, kPrologue, sizeof kPrologue - 1);
        if (err == NOISE_ERROR_NONE && server)
            err = noise_dhstate_set_keypair_private(noise_handshakestate_get_local_keypair_dh(hs), o_.server_secret->data(), 32);
        if (err == NOISE_ERROR_NONE) err = noise_handshakestate_start(hs);
        return err == NOISE_ERROR_NONE ? std::string() : noise_error("cannot start the secure handshake", err);
    }

    // After the last handshake message: transport CipherStates and our unreliable key.
    std::string split(Peer& p) {
        NoiseCipherState *send = nullptr, *recv = nullptr;
        if (const int err = noise_handshakestate_split(p.hs.get(), &send, &recv); err != NOISE_ERROR_NONE)
            return noise_error("secure handshake failed", err);
        p.send_r.reset(send);
        p.recv_r.reset(recv);
        p.hs.reset();
        p.send_u = new_cipher();
        p.recv_u = new_cipher();
        if (!p.send_u || !p.recv_u) return "secure handshake failed: no ChaChaPoly cipher";
        if (auto st = random_bytes(p.send_u_key); !st) return st.error().message;
        if (noise_cipherstate_init_key(p.send_u.get(), p.send_u_key.data(), 32) != NOISE_ERROR_NONE)
            return "secure handshake failed: cannot set the unreliable key";
        return {};
    }

    void end_client(PeerId id, Peer& p, std::string reason, std::vector<TransportEvent>& out) {
        VICTUS_LOG_WARN("net", "secure session: {}", reason);
        p.wipe();
        peers_.erase(id);
        inner_->disconnect(id);
        out.push_back({TransportEvent::Type::Disconnected, id, Channel::Reliable, {}, std::move(reason)});
    }
    void end_server(PeerId id, Peer& p, std::string_view why) {
        VICTUS_LOG_WARN("net", "secure session with peer {} refused: {}", id, why);
        p.wipe();
        peers_.erase(id);
        inner_->disconnect(id);
    }

    void handle(TransportEvent& ev, std::vector<TransportEvent>& out) {
        const bool server = o_.server_secret.has_value();
        switch (ev.type) {
        case TransportEvent::Type::Connected: {
            Peer& p = peers_[ev.peer];
            p.started = now_;
            if (server) {
                p.state = State::AwaitHello;
                return;
            }
            // Client: Noise message 1 (a fresh ephemeral key).
            if (std::string why = start_handshake(p); !why.empty()) return end_client(ev.peer, p, std::move(why), out);
            std::vector<std::uint8_t> hello(kHelloPrefix + kNoiseMessage1 + 16);
            hello[0] = kClientHello;
            std::memcpy(hello.data() + 1, "VSEC", 4);
            hello[5] = kVersion;
            NoiseBuffer buf;
            noise_buffer_set_output(buf, hello.data() + kHelloPrefix, hello.size() - kHelloPrefix);
            if (const int err = noise_handshakestate_write_message(p.hs.get(), &buf, nullptr); err != NOISE_ERROR_NONE)
                return end_client(ev.peer, p, noise_error("secure handshake failed", err), out);
            hello.resize(kHelloPrefix + buf.size);
            inner_->send(ev.peer, Channel::Reliable, hello);
            p.state = State::AwaitServer;
            return;
        }
        case TransportEvent::Type::Disconnected: {
            const auto it = peers_.find(ev.peer);
            if (it == peers_.end()) return;
            const bool was_open = it->second.state == State::Open;
            it->second.wipe();
            peers_.erase(it);
            // The session layer only knows open sessions (and, on clients, the pending connect).
            if (was_open || !server) out.push_back(std::move(ev));
            return;
        }
        case TransportEvent::Type::Received: break;
        }
        const auto it = peers_.find(ev.peer);
        if (it == peers_.end()) return;
        Peer& p = it->second;
        const PeerId id = ev.peer;
        const auto& d = ev.data;
        switch (p.state) {
        case State::AwaitHello: {
            if (ev.channel != Channel::Reliable || d.size() < kHelloPrefix || d[0] != kClientHello ||
                std::memcmp(d.data() + 1, "VSEC", 4) != 0)
                return end_server(id, p, "not a secure client (connect with encryption enabled)");
            if (d[5] != kVersion) return end_server(id, p, "unsupported secure session version");
            if (d.size() != kHelloPrefix + kNoiseMessage1) return end_server(id, p, "malformed secure hello");
            if (std::string why = start_handshake(p); !why.empty()) return end_server(id, p, why);
            NoiseBuffer in;
            noise_buffer_set_input(in, const_cast<std::uint8_t*>(d.data() + kHelloPrefix), kNoiseMessage1);
            if (const int err = noise_handshakestate_read_message(p.hs.get(), &in, nullptr); err != NOISE_ERROR_NONE)
                return end_server(id, p, noise_error("bad secure hello", err));
            std::vector<std::uint8_t> reply(1 + kNoiseMessage2 + 16);
            reply[0] = kServerHello;
            NoiseBuffer outb;
            noise_buffer_set_output(outb, reply.data() + 1, reply.size() - 1);
            if (const int err = noise_handshakestate_write_message(p.hs.get(), &outb, nullptr); err != NOISE_ERROR_NONE)
                return end_server(id, p, noise_error("secure handshake failed", err));
            reply.resize(1 + outb.size);
            if (std::string why = split(p); !why.empty()) return end_server(id, p, why);
            inner_->send(id, Channel::Reliable, reply);
            p.state = State::AwaitAuth;
            return;
        }
        case State::AwaitServer: {
            if (ev.channel != Channel::Reliable || d.size() != 1 + kNoiseMessage2 || d[0] != kServerHello)
                return end_client(id, p, "the server does not use encryption (or is not a VICTUS server)", out);
            NoiseBuffer in;
            noise_buffer_set_input(in, const_cast<std::uint8_t*>(d.data() + 1), kNoiseMessage2);
            if (noise_handshakestate_read_message(p.hs.get(), &in, nullptr) != NOISE_ERROR_NONE)
                return end_client(id, p, "the server could not prove it holds its key", out);
            Key ss{};
            if (noise_dhstate_get_public_key(noise_handshakestate_get_remote_public_key_dh(p.hs.get()), ss.data(), 32) !=
                NOISE_ERROR_NONE)
                return end_client(id, p, "the server sent no static key", out);
            if (o_.expected_server_key && crypto_verify32(o_.expected_server_key->data(), ss.data()) != 0)
                return end_client(id, p, "server key mismatch: expected " + key_to_hex(*o_.expected_server_key) + ", got " + key_to_hex(ss), out);
            if (std::string why = split(p); !why.empty()) return end_client(id, p, std::move(why), out);
            p.remote_static = ss;
            p.has_remote_static = true;
            const std::size_t pw = std::min(o_.password.size(), kMaxPassword);
            std::vector<std::uint8_t> auth(32 + pw);
            std::memcpy(auth.data(), p.send_u_key.data(), 32);
            if (pw) std::memcpy(auth.data() + 32, o_.password.data(), pw);
            seal(id, p, Channel::Reliable, kAuth, auth);
            crypto_wipe(auth.data(), auth.size());
            p.state = State::AwaitAccept;
            return;
        }
        default: break;
        }
        // Encrypted traffic.
        std::vector<std::uint8_t> plain;
        if (!open(p, ev.channel, d, plain)) {
            ++p.rejected;
            if (p.rejected == 1 || p.rejected % 100 == 0)
                VICTUS_LOG_WARN("net", "discarded {} forged, corrupted or replayed packet(s) from peer {}", p.rejected, id);
            return;
        }
        const std::uint8_t kind = plain[0];
        switch (p.state) {
        case State::AwaitAuth: {
            if (kind != kAuth || ev.channel != Channel::Reliable || plain.size() < 1 + 32)
                return end_server(id, p, "expected authentication");
            std::memcpy(p.recv_u_key.data(), plain.data() + 1, 32);
            p.has_recv_u = true;
            bool ok = true;
            if (!o_.password.empty()) {
                // Compare fixed-size hashes in constant time.
                std::uint8_t want[32], got[32];
                crypto_blake2b(want, 32, reinterpret_cast<const std::uint8_t*>(o_.password.data()),
                               std::min(o_.password.size(), kMaxPassword));
                crypto_blake2b(got, 32, plain.data() + 1 + 32, plain.size() - 1 - 32);
                ok = crypto_verify32(want, got) == 0;
            }
            crypto_wipe(plain.data(), plain.size());
            if (!ok) {
                static const std::string kWrong = "wrong password";
                seal(id, p, Channel::Reliable, kReject,
                     std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(kWrong.data()), kWrong.size()));
                return end_server(id, p, "wrong password");
            }
            seal(id, p, Channel::Reliable, kAccept, p.send_u_key);
            p.state = State::Open;
            out.push_back({TransportEvent::Type::Connected, id, Channel::Reliable, {}, {}});
            return;
        }
        case State::AwaitAccept: {
            if (kind == kAccept && plain.size() == 1 + 32) {
                std::memcpy(p.recv_u_key.data(), plain.data() + 1, 32);
                crypto_wipe(plain.data(), plain.size());
                p.has_recv_u = true;
                p.state = State::Open;
                out.push_back({TransportEvent::Type::Connected, id, Channel::Reliable, {}, {}});
                return;
            }
            std::string why = kind == kReject ? std::string(plain.begin() + 1, plain.end()) : "unexpected handshake message";
            return end_client(id, p, "server refused the connection: " + why, out);
        }
        case State::Open:
            if (kind != kApp) return;
            plain.erase(plain.begin());
            out.push_back({TransportEvent::Type::Received, id, ev.channel, std::move(plain), {}});
            return;
        default: return;
        }
    }

    std::unique_ptr<Transport> inner_;
    SecureOptions o_;
    std::unordered_map<PeerId, Peer> peers_;
    std::vector<TransportEvent> scratch_;
    double now_{0};
};

} // namespace

std::unique_ptr<Transport> with_encryption(std::unique_ptr<Transport> inner, SecureOptions options) {
    return std::make_unique<SecureTransport>(std::move(inner), std::move(options));
}

} // namespace victus::net

// noise-c draws ephemeral keys through these hooks; VICTUS supplies its OS generator
// (getrandom / arc4random / BCryptGenRandom) instead of noise-c's rand_os.c. A secure session
// cannot continue without randomness, so a failure aborts.
extern "C" void noise_rand_bytes(void* bytes, std::size_t size) {
    if (!victus::os_random_bytes(std::span<std::uint8_t>(static_cast<std::uint8_t*>(bytes), size))) {
        VICTUS_LOG_ERROR("net", "the operating system random number generator failed");
        std::abort();
    }
}
extern "C" void ed25519_randombytes_unsafe(void* bytes, std::size_t size) { noise_rand_bytes(bytes, size); }
