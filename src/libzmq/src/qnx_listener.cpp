/* SPDX-License-Identifier: MPL-2.0 */

#include "precompiled.hpp"

#if defined ZMQ_HAVE_QNX_TRANSPORT

#include "qnx_listener.hpp"
#include "qnx_address.hpp"
#include "qnx_engine.hpp"
#include "qnx_transport.hpp"
#include "session_base.hpp"
#include "socket_base.hpp"
#include "err.hpp"

#include <string.h>
#include <unistd.h>
#include <sys/neutrino.h>

//  Private pulse code the listener sends to its own channel to stop
//  the accept thread. System pulse codes are all negative, so a
//  positive code cannot collide with them.
#define QNX_LISTENER_TERM_PULSE 0x51

zmq::qnx_listener_t::qnx_listener_t (io_thread_t *io_thread_,
                                     socket_base_t *socket_,
                                     const options_t &options_) :
    own_t (io_thread_, options_),
    io_object_t (io_thread_),
    _socket (socket_),
    _attach (NULL),
    _self_coid (-1),
    _accept_started (false),
    _terminating (false)
{
}

zmq::qnx_listener_t::~qnx_listener_t ()
{
    zmq_assert (!_attach);
    zmq_assert (!_accept_started);
}

int zmq::qnx_listener_t::set_local_address (const char *addr_)
{
    qnx_address_t addr;
    int rc = addr.resolve (addr_);
    if (rc != 0) {
        return -1;
    }
    _name = addr.name ();
    rc = addr.to_string (_endpoint);
    errno_assert (rc == 0);

    _attach = name_attach (NULL, _name.c_str (), 0);
    if (!_attach) {
        return -1;
    }

    //  A coid to our own channel, used to deliver the termination
    //  pulse to the accept thread.
    _self_coid =
      ConnectAttach (0, getpid (), _attach->chid, _NTO_SIDE_CHANNEL, 0);
    if (_self_coid == -1) {
        const int saved_errno = errno;
        name_detach (_attach, 0);
        _attach = NULL;
        errno = saved_errno;
        return -1;
    }

    return 0;
}

int zmq::qnx_listener_t::get_local_address (std::string &addr_) const
{
    addr_ = _endpoint;
    return addr_.empty () ? -1 : 0;
}

void zmq::qnx_listener_t::process_plug ()
{
    _accept_thread.start (&qnx_listener_t::accept_thread_entry, this,
                          "qnx-listener");
    _accept_started = true;
}

void zmq::qnx_listener_t::process_term (int linger_)
{
    _terminating = true;
    if (_accept_started) {
        MsgSendPulse (_self_coid, -1, QNX_LISTENER_TERM_PULSE, 0);
        _accept_thread.stop ();
        _accept_started = false;
    }
    if (_self_coid != -1) {
        ConnectDetach (_self_coid);
        _self_coid = -1;
    }
    if (_attach) {
        name_detach (_attach, 0);
        _attach = NULL;
    }
    own_t::process_term (linger_);
}

void zmq::qnx_listener_t::accept_thread_entry (void *arg_)
{
    static_cast<qnx_listener_t *> (arg_)->accept_loop ();
}

void zmq::qnx_listener_t::accept_loop ()
{
    while (!_terminating) {
        qnx_rx_t rx;
        const int rc = qnx_recv_header (_attach->chid, &rx);
        if (rc == -1) {
            if (_terminating) {
                break;
            }
            continue;
        }
        if (rx.rcvid == 0) {
            if (rx.pulse.code == QNX_LISTENER_TERM_PULSE) {
                break;
            }
            //  Disconnect pulses for clients that died mid-handshake
            //  and any other pulses carry no per-connection state on
            //  the listener channel; ignore them.
            continue;
        }

        if (rx.header.type != qnx_msg_hello
            || rx.msglen != sizeof (qnx_hello_t)) {
            MsgError (rx.rcvid, EPROTO);
            continue;
        }

        qnx_hello_t hello;
        memcpy (&hello, &rx.header, sizeof (rx.header));
        memcpy (reinterpret_cast<char *> (&hello) + sizeof (rx.header),
                rx.stage, rx.staged);
        const size_t rest = sizeof (hello) - qnx_stage_size;
        if (rest > 0) {
            const ssize_t nread =
              MsgRead (rx.rcvid,
                       reinterpret_cast<char *> (&hello) + qnx_stage_size,
                       rest, static_cast<int> (qnx_stage_size));
            if (nread < 0 || static_cast<size_t> (nread) != rest) {
                MsgError (rx.rcvid, EIO);
                continue;
            }
        }

        if (hello.header.length != sizeof (hello) - sizeof (hello.header)
            || hello.version != qnx_wire_version
            || hello.routing_id_size > qnx_max_routing_id_size
            || !qnx_check_socket_type (options.type,
                                       static_cast<int> (hello.socket_type))) {
            MsgError (rx.rcvid, EPROTO);
            continue;
        }

        //  Per-connection data channel for this peer.
        const int chid = ChannelCreate (_NTO_CHF_DISCONNECT);
        if (chid == -1) {
            MsgError (rx.rcvid, errno);
            continue;
        }
        const int peer_coid =
          ConnectAttach (0, hello.reply_pid, hello.reply_chid, 0, 0);
        if (peer_coid == -1) {
            const int saved_errno = errno;
            ChannelDestroy (chid);
            MsgError (rx.rcvid, saved_errno);
            continue;
        }

        qnx_ready_t ready;
        memset (&ready, 0, sizeof (ready));
        ready.header.type = qnx_msg_ready;
        ready.header.flags = 0;
        ready.header.length =
          static_cast<uint32_t> (sizeof (ready) - sizeof (ready.header));
        ready.version = qnx_wire_version;
        ready.socket_type = static_cast<uint32_t> (options.type);
        ready.pid = getpid ();
        ready.chid = chid;
        ready.routing_id_size =
          static_cast<uint32_t> (options.routing_id_size);
        if (options.routing_id_size > 0) {
            memcpy (ready.routing_id, options.routing_id,
                    options.routing_id_size);
        }

        if (MsgReply (rx.rcvid, 0, &ready, sizeof (ready)) == -1) {
            ConnectDetach (peer_coid);
            ChannelDestroy (chid);
            continue;
        }

        const std::string peer_routing_id (hello.routing_id,
                                           hello.routing_id_size);
        create_session (chid, peer_coid, peer_routing_id);
    }
}

void zmq::qnx_listener_t::create_session (
  int chid_, int peer_coid_, const std::string &peer_routing_id_)
{
    const endpoint_uri_pair_t endpoint_pair (_endpoint, _endpoint,
                                             endpoint_type_bind);

    qnx_engine_t *engine = new (std::nothrow)
      qnx_engine_t (options, chid_, peer_coid_, peer_routing_id_,
                    endpoint_pair);
    alloc_assert (engine);

    io_thread_t *io_thread = choose_io_thread (options.affinity);
    zmq_assert (io_thread);

    session_base_t *session =
      session_base_t::create (io_thread, false, _socket, options, NULL);
    errno_assert (session);
    session->inc_seqnum ();
    launch_child (session);
    send_attach (session, engine, false);

    _socket->event_accepted (endpoint_pair, chid_);
}

#endif
