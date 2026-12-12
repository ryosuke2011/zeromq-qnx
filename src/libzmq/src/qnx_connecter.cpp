/* SPDX-License-Identifier: MPL-2.0 */

#include "precompiled.hpp"

#if defined ZMQ_HAVE_QNX_TRANSPORT

#include "qnx_connecter.hpp"
#include "qnx_address.hpp"
#include "qnx_engine.hpp"
#include "qnx_transport.hpp"
#include "session_base.hpp"
#include "socket_base.hpp"
#include "address.hpp"
#include "random.hpp"
#include "err.hpp"

#include <string.h>
#include <limits>
#include <unistd.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>

zmq::qnx_connecter_t::qnx_connecter_t (io_thread_t *io_thread_,
                                       session_base_t *session_,
                                       const options_t &options_,
                                       address_t *addr_,
                                       bool delayed_start_) :
    own_t (io_thread_, options_),
    io_object_t (io_thread_),
    _addr (addr_),
    _session (session_),
    _socket (session_->get_socket ()),
    _delayed_start (delayed_start_),
    _reconnect_timer_started (false),
    _current_reconnect_ivl (-1)
{
    zmq_assert (_addr);
    _addr->to_string (_endpoint);
}

zmq::qnx_connecter_t::~qnx_connecter_t ()
{
    zmq_assert (!_reconnect_timer_started);
}

void zmq::qnx_connecter_t::process_plug ()
{
    if (_delayed_start) {
        add_reconnect_timer ();
    } else {
        start_connecting ();
    }
}

void zmq::qnx_connecter_t::process_term (int linger_)
{
    if (_reconnect_timer_started) {
        cancel_timer (reconnect_timer_id);
        _reconnect_timer_started = false;
    }
    own_t::process_term (linger_);
}

void zmq::qnx_connecter_t::timer_event (int id_)
{
    zmq_assert (id_ == reconnect_timer_id);
    _reconnect_timer_started = false;
    start_connecting ();
}

void zmq::qnx_connecter_t::add_reconnect_timer ()
{
    if (options.reconnect_ivl > 0) {
        const int interval = get_new_reconnect_ivl ();
        add_timer (interval, reconnect_timer_id);
        _socket->event_connect_retried (
          make_unconnected_connect_endpoint_pair (_endpoint), interval);
        _reconnect_timer_started = true;
    }
}

int zmq::qnx_connecter_t::get_new_reconnect_ivl ()
{
    //  Same backoff policy as stream_connecter_base_t.
    if (options.reconnect_ivl_max > 0) {
        int candidate_interval = 0;
        if (_current_reconnect_ivl == -1) {
            candidate_interval = options.reconnect_ivl;
        } else if (_current_reconnect_ivl
                   > std::numeric_limits<int>::max () / 2) {
            candidate_interval = std::numeric_limits<int>::max ();
        } else {
            candidate_interval = _current_reconnect_ivl * 2;
        }

        if (candidate_interval > options.reconnect_ivl_max) {
            _current_reconnect_ivl = options.reconnect_ivl_max;
        } else {
            _current_reconnect_ivl = candidate_interval;
        }
        return _current_reconnect_ivl;
    }

    if (_current_reconnect_ivl == -1) {
        _current_reconnect_ivl = options.reconnect_ivl;
    }
    const int random_jitter = generate_random () % options.reconnect_ivl;
    const int interval =
      _current_reconnect_ivl < std::numeric_limits<int>::max () - random_jitter
        ? _current_reconnect_ivl + random_jitter
        : std::numeric_limits<int>::max ();
    return interval;
}

void zmq::qnx_connecter_t::retry_or_fail ()
{
    if (options.reconnect_ivl >= 0) {
        add_reconnect_timer ();
    } else {
        send_conn_failed (_session);
        terminate ();
    }
}

void zmq::qnx_connecter_t::start_connecting ()
{
    const std::string &name = _addr->resolved.qnx_addr->name ();

    const int hello_coid = name_open (name.c_str (), 0);
    if (hello_coid == -1) {
        //  The server is not (yet) registered in the namespace; the
        //  expected QNX service behavior is to keep retrying until
        //  the name appears.
        retry_or_fail ();
        return;
    }

    const int chid = ChannelCreate (_NTO_CHF_DISCONNECT);
    if (chid == -1) {
        name_close (hello_coid);
        retry_or_fail ();
        return;
    }

    qnx_hello_t hello;
    memset (&hello, 0, sizeof (hello));
    hello.header.type = qnx_msg_hello;
    hello.header.flags = 0;
    hello.header.length =
      static_cast<uint32_t> (sizeof (hello) - sizeof (hello.header));
    hello.version = qnx_wire_version;
    hello.socket_type = static_cast<uint32_t> (options.type);
    hello.reply_pid = getpid ();
    hello.reply_chid = chid;
    hello.routing_id_size = static_cast<uint32_t> (options.routing_id_size);
    if (options.routing_id_size > 0) {
        memcpy (hello.routing_id, options.routing_id,
                options.routing_id_size);
    }

    qnx_ready_t ready;
    memset (&ready, 0, sizeof (ready));
    const int rc = MsgSend (hello_coid, &hello, sizeof (hello), &ready,
                            sizeof (ready));
    name_close (hello_coid);
    if (rc == -1) {
        //  The server died between name_open and the handshake.
        ChannelDestroy (chid);
        retry_or_fail ();
        return;
    }

    if (ready.header.type != qnx_msg_ready
        || ready.header.length != sizeof (ready) - sizeof (ready.header)
        || ready.version != qnx_wire_version
        || ready.routing_id_size > qnx_max_routing_id_size
        || !qnx_check_socket_type (options.type,
                                   static_cast<int> (ready.socket_type))) {
        //  A peer that answers but cannot speak our protocol (or
        //  whose socket type cannot pair with ours) will not become
        //  compatible by retrying.
        ChannelDestroy (chid);
        send_conn_failed (_session);
        terminate ();
        return;
    }

    const int peer_coid = ConnectAttach (0, ready.pid, ready.chid, 0, 0);
    if (peer_coid == -1) {
        ChannelDestroy (chid);
        retry_or_fail ();
        return;
    }

    const endpoint_uri_pair_t endpoint_pair (_endpoint, _endpoint,
                                             endpoint_type_connect);
    const std::string peer_routing_id (ready.routing_id,
                                       ready.routing_id_size);

    qnx_engine_t *engine = new (std::nothrow)
      qnx_engine_t (options, chid, peer_coid, peer_routing_id,
                    endpoint_pair);
    alloc_assert (engine);

    //  Attach the engine to the corresponding session object.
    send_attach (_session, engine);

    //  Shut the connecter down.
    terminate ();

    _socket->event_connected (endpoint_pair, chid);
}

#endif
