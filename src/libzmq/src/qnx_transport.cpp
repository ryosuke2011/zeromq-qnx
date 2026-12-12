/* SPDX-License-Identifier: MPL-2.0 */

#include "precompiled.hpp"

#if defined ZMQ_HAVE_QNX_TRANSPORT

#include "qnx_transport.hpp"

#include <string.h>
#include <sys/neutrino.h>

int zmq::qnx_recv_header (int chid_, qnx_rx_t *rx_)
{
    union
    {
        char raw[qnx_stage_size];
        struct _pulse pulse;
        qnx_wire_header_t header;
    } u;

    struct _msg_info info;
    const int rcvid = MsgReceive (chid_, u.raw, sizeof (u.raw), &info);
    if (rcvid == -1) {
        rx_->rcvid = -1;
        return -1;
    }
    if (rcvid == 0) {
        rx_->rcvid = 0;
        rx_->pulse = u.pulse;
        return 0;
    }

    rx_->rcvid = rcvid;
    rx_->header = u.header;
    rx_->msglen = static_cast<size_t> (info.srcmsglen);
    const size_t received = static_cast<size_t> (info.msglen);
    rx_->staged = received > sizeof (qnx_wire_header_t)
                    ? received - sizeof (qnx_wire_header_t)
                    : 0;
    if (rx_->staged > 0) {
        memcpy (rx_->stage, u.raw + sizeof (qnx_wire_header_t), rx_->staged);
    }
    return rcvid;
}

bool zmq::qnx_check_socket_type (int local_type_, int peer_type_)
{
    //  Numeric mirror of mechanism_t::check_socket_type: the set of
    //  peer socket types a local socket type may talk to.
    switch (local_type_) {
        case ZMQ_REQ:
            return peer_type_ == ZMQ_REP || peer_type_ == ZMQ_ROUTER;
        case ZMQ_REP:
            return peer_type_ == ZMQ_REQ || peer_type_ == ZMQ_DEALER;
        case ZMQ_DEALER:
            return peer_type_ == ZMQ_REP || peer_type_ == ZMQ_DEALER
                   || peer_type_ == ZMQ_ROUTER;
        case ZMQ_ROUTER:
            return peer_type_ == ZMQ_REQ || peer_type_ == ZMQ_DEALER
                   || peer_type_ == ZMQ_ROUTER;
        case ZMQ_PUSH:
            return peer_type_ == ZMQ_PULL;
        case ZMQ_PULL:
            return peer_type_ == ZMQ_PUSH;
        case ZMQ_PUB:
            return peer_type_ == ZMQ_SUB || peer_type_ == ZMQ_XSUB;
        case ZMQ_SUB:
            return peer_type_ == ZMQ_PUB || peer_type_ == ZMQ_XPUB;
        case ZMQ_XPUB:
            return peer_type_ == ZMQ_SUB || peer_type_ == ZMQ_XSUB;
        case ZMQ_XSUB:
            return peer_type_ == ZMQ_PUB || peer_type_ == ZMQ_XPUB;
        case ZMQ_PAIR:
            return peer_type_ == ZMQ_PAIR;
#ifdef ZMQ_BUILD_DRAFT_API
        case ZMQ_SERVER:
            return peer_type_ == ZMQ_CLIENT;
        case ZMQ_CLIENT:
            return peer_type_ == ZMQ_SERVER;
        case ZMQ_RADIO:
            return peer_type_ == ZMQ_DISH;
        case ZMQ_DISH:
            return peer_type_ == ZMQ_RADIO;
        case ZMQ_GATHER:
            return peer_type_ == ZMQ_SCATTER;
        case ZMQ_SCATTER:
            return peer_type_ == ZMQ_GATHER;
        case ZMQ_DGRAM:
            return peer_type_ == ZMQ_DGRAM;
        case ZMQ_PEER:
            return peer_type_ == ZMQ_PEER;
        case ZMQ_CHANNEL:
            return peer_type_ == ZMQ_CHANNEL;
#endif
        default:
            return false;
    }
}

#endif
