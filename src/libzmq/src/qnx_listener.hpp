/* SPDX-License-Identifier: MPL-2.0 */

#ifndef __ZMQ_QNX_LISTENER_HPP_INCLUDED__
#define __ZMQ_QNX_LISTENER_HPP_INCLUDED__

#if defined ZMQ_HAVE_QNX_TRANSPORT

#include <string>

#include "own.hpp"
#include "io_object.hpp"
#include "options.hpp"
#include "thread.hpp"

#include <sys/dispatch.h>

namespace zmq
{
class io_thread_t;
class socket_base_t;

//  Listener for the qnx:// transport. Unlike the fd-based listeners
//  it owns an accept thread: name_attach gives us a channel, not a
//  pollable fd with accept semantics, so HELLO handshakes are
//  received by a thread blocked in MsgReceive. Accepted connections
//  are handed to sessions with the usual launch_child + send_attach
//  commands, which are mailbox-based and safe to issue from here.
class qnx_listener_t ZMQ_FINAL : public own_t, public io_object_t
{
  public:
    qnx_listener_t (zmq::io_thread_t *io_thread_,
                    zmq::socket_base_t *socket_,
                    const options_t &options_);
    ~qnx_listener_t ();

    //  Set address to listen on.
    int set_local_address (const char *addr_);

    int get_local_address (std::string &addr_) const;

  protected:
    //  own_t handlers.
    void process_plug ();
    void process_term (int linger_);

  private:
    static void accept_thread_entry (void *arg_);
    void accept_loop ();
    void create_session (int chid_,
                         int peer_coid_,
                         const std::string &peer_routing_id_);

    socket_base_t *_socket;
    name_attach_t *_attach;
    int _self_coid;
    std::string _endpoint;
    std::string _name;

    thread_t _accept_thread;
    bool _accept_started;
    bool _terminating;

    ZMQ_NON_COPYABLE_NOR_MOVABLE (qnx_listener_t)
};
}

#endif

#endif
