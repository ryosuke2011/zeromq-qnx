/* SPDX-License-Identifier: MPL-2.0 */

#ifndef __ZMQ_QNX_CONNECTER_HPP_INCLUDED__
#define __ZMQ_QNX_CONNECTER_HPP_INCLUDED__

#if defined ZMQ_HAVE_QNX_TRANSPORT

#include <string>

#include "own.hpp"
#include "io_object.hpp"
#include "options.hpp"

namespace zmq
{
class io_thread_t;
class session_base_t;
class socket_base_t;
struct address_t;

//  Connecter for the qnx:// transport, modeled on
//  stream_connecter_base_t but without an fd: connection
//  establishment is a name_open plus one synchronous HELLO/READY
//  message exchange, retried on the standard reconnect interval
//  until the server's name appears in the namespace.
class qnx_connecter_t ZMQ_FINAL : public own_t, public io_object_t
{
  public:
    qnx_connecter_t (zmq::io_thread_t *io_thread_,
                     zmq::session_base_t *session_,
                     const options_t &options_,
                     address_t *addr_,
                     bool delayed_start_);
    ~qnx_connecter_t ();

  protected:
    //  own_t handlers.
    void process_plug ();
    void process_term (int linger_);

    //  i_poll_events handler.
    void timer_event (int id_);

  private:
    void start_connecting ();
    void add_reconnect_timer ();
    int get_new_reconnect_ivl ();
    void retry_or_fail ();

    address_t *_addr;
    session_base_t *_session;
    socket_base_t *_socket;
    std::string _endpoint;
    const bool _delayed_start;
    bool _reconnect_timer_started;
    int _current_reconnect_ivl;

    enum
    {
        reconnect_timer_id = 1
    };

    ZMQ_NON_COPYABLE_NOR_MOVABLE (qnx_connecter_t)
};
}

#endif

#endif
