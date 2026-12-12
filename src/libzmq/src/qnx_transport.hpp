/* SPDX-License-Identifier: MPL-2.0 */

#ifndef __ZMQ_QNX_TRANSPORT_HPP_INCLUDED__
#define __ZMQ_QNX_TRANSPORT_HPP_INCLUDED__

#if defined ZMQ_HAVE_QNX_TRANSPORT

#include <stdint.h>
#include <stddef.h>
#include <string>

#include <sys/neutrino.h>

namespace zmq
{
//  Wire format of the qnx:// transport.
//
//  Every QNX message starts with a fixed-size header. The transport is
//  frame-faithful: one ZMQ frame maps to exactly one QNX DATA message,
//  with the MORE bit carried in the header flags. No byte-stream
//  framing (ZMTP) is emulated; peers are always this build of libzmq,
//  the same scope upstream accepts for its UDP engine.
//
//  Connection establishment uses two further message types on the
//  listener's name_attach channel: HELLO (client -> listener) and the
//  MsgReply payload READY (listener -> client). After the handshake
//  both peers hold a dedicated per-connection channel plus a coid to
//  the peer's channel, and only DATA and BATCH messages flow.
//
//  BATCH (wave 2) coalesces several frames into one QNX message to
//  amortize the MsgSend rendezvous across them. Its payload is:
//  uint32 frame count, then per frame a uint32 flags word (the
//  frame's qnx_flag_* bits), a uint32 length and the payload bytes.
//  Frame boundaries and MORE bits survive bit-exact - a batch is a
//  container, not a stream - so frame-faithfulness is unchanged.
//  The sender only ever batches frames that are already queued; it
//  never waits to fill a batch, and a lone frame keeps the plain
//  DATA form, so the request/reply latency path is byte-identical
//  to wave 1.

struct qnx_wire_header_t
{
    uint32_t type;   //  qnx_msg_* below
    uint32_t flags;  //  qnx_flag_* below (DATA only)
    uint32_t length; //  payload bytes following the header
};

enum
{
    qnx_msg_hello = 1,
    qnx_msg_ready = 2,
    qnx_msg_data = 3,
    qnx_msg_batch = 4
};

//  Batching limits of the wave-2 output path: at most this many
//  frames, and at most this many payload bytes, per BATCH message.
//  A single frame larger than the byte limit is never batched; it
//  travels alone in the DATA form, as in wave 1.
enum
{
    qnx_batch_max_frames = 32,
    qnx_batch_max_payload = 65536
};

enum
{
    qnx_flag_more = 0x01
};

enum
{
    qnx_wire_version = 1
};

//  Maximum size of a routing-id blob exchanged in the handshake.
//  Matches the storage bound of options_t::routing_id.
enum
{
    qnx_max_routing_id_size = 256
};

struct qnx_hello_t
{
    qnx_wire_header_t header;
    uint32_t version;
    uint32_t socket_type;
    int32_t reply_pid;
    int32_t reply_chid;
    uint32_t routing_id_size;
    char routing_id[qnx_max_routing_id_size];
};

struct qnx_ready_t
{
    qnx_wire_header_t header;
    uint32_t version;
    uint32_t socket_type;
    int32_t pid;
    int32_t chid;
    uint32_t routing_id_size;
    char routing_id[qnx_max_routing_id_size];
};

//  Result of receiving the first chunk of the next message (or a
//  pulse) on a qnx:// channel. The kernel stages up to
//  qnx_stage_size bytes of the message; any remainder is fetched by
//  the caller with MsgRead at offset qnx_stage_size.
enum
{
    qnx_stage_size = 64
};

struct qnx_rx_t
{
    int rcvid; //  > 0: message; 0: pulse; -1: error (errno set)
    struct _pulse pulse;
    qnx_wire_header_t header;
    size_t msglen; //  full sender message length, header included
    size_t staged; //  payload bytes already present in stage[]
    char stage[qnx_stage_size - sizeof (qnx_wire_header_t)];
};

//  Receive the first chunk of the next message or pulse on chid_.
//  Returns rx_->rcvid. The sender of a message stays blocked until
//  the caller replies (MsgReply/MsgError) or reads the remainder
//  (MsgRead) and then replies.
int qnx_recv_header (int chid_, qnx_rx_t *rx_);

//  Socket-type compatibility of a qnx:// handshake, mirroring the
//  pairings mechanism_t::check_socket_type enforces for ZMTP.
bool qnx_check_socket_type (int local_type_, int peer_type_);
}

#endif

#endif
