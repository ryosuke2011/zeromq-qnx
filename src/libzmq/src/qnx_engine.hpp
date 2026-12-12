/* SPDX-License-Identifier: MPL-2.0 */

#ifndef __ZMQ_QNX_ENGINE_HPP_INCLUDED__
#define __ZMQ_QNX_ENGINE_HPP_INCLUDED__

#if defined ZMQ_HAVE_QNX_TRANSPORT

#include "io_object.hpp"
#include "i_engine.hpp"
#include "options.hpp"
#include "signaler.hpp"
#include "thread.hpp"
#include "mutex.hpp"
#include "condition_variable.hpp"

#include <deque>
#include <string>

namespace zmq
{
class io_thread_t;
class session_base_t;

//  Engine for the qnx:// transport, modeled on udp_engine_t (a non-fd
//  engine): the QNX handshake has already completed by the time the
//  engine exists, so there is no handshake stage.
//
//  Input: a dedicated reader thread blocks in MsgReceive on the
//  connection's channel and hands complete frames to the I/O thread
//  through a bounded queue plus a signaler; beyond the queue's
//  capacity the reader holds the sender's rcvid unreplied, which is
//  where QNX rendezvous turns into backpressure.
//
//  Output (wave 2): restart_output() on the I/O thread no longer
//  sends synchronously. It copies frames from the session pipe into
//  a bounded send queue, and a dedicated sender thread performs the
//  MsgSendv rendezvous, coalescing whatever frames are already
//  queued into one BATCH message (a lone frame keeps the wave-1
//  DATA form). The two bounded queues are the flow-control credit
//  window: send queue full -> the I/O thread stops pulling from the
//  pipe and ZMQ HWM accounting applies; receive queue full -> the
//  reader stops replying and the peer's sender blocks. Frame order
//  and frame boundaries are preserved end to end.
class qnx_engine_t ZMQ_FINAL : public io_object_t, public i_engine
{
  public:
    //  Takes ownership of chid_ (the per-connection receive channel)
    //  and peer_coid_ (send handle to the peer's channel).
    qnx_engine_t (const options_t &options_,
                  int chid_,
                  int peer_coid_,
                  const std::string &peer_routing_id_,
                  const endpoint_uri_pair_t &endpoint_);
    ~qnx_engine_t ();

    bool has_handshake_stage () ZMQ_FINAL { return false; }

    //  i_engine interface implementation.
    void plug (zmq::io_thread_t *io_thread_,
               class session_base_t *session_);
    void terminate ();
    bool restart_input ();
    void restart_output ();
    void zap_msg_available () {}
    const endpoint_uri_pair_t &get_endpoint () const;

    //  i_poll_events interface implementation.
    void in_event ();

  private:
    struct frame_t
    {
        std::string data;
        bool more;

        frame_t () : more (false) {}
    };

    //  Capacity of the reader thread's handoff queue. Beyond this the
    //  reader holds the sender's rcvid unreplied, which is where QNX
    //  rendezvous turns into backpressure.
    enum
    {
        queue_capacity = 256
    };

    //  Capacity of the sender thread's queue. Beyond this the I/O
    //  thread stops pulling from the session pipe (one pulled frame
    //  is held in a pending slot) and the usual ZMQ HWM accounting
    //  becomes the backpressure.
    enum
    {
        send_queue_capacity = 1024
    };

    static void reader_thread_entry (void *arg_);
    void reader_loop ();
    bool enqueue_frame (const frame_t &frame_, int rcvid_);
    bool enqueue_frame_noreply (const frame_t &frame_);
    bool read_payload (const struct qnx_rx_t &rx_, std::string &out_);
    void poke ();
    void set_peer_dead ();
    bool is_terminating ();
    void error (error_reason_t reason_);
    void stop_reader ();

    static void sender_thread_entry (void *arg_);
    void sender_loop ();
    bool try_enqueue_send (const frame_t &frame_);
    bool sender_stopping ();
    int send_frame (const void *data_, size_t size_, bool more_);
    int send_batch (const std::deque<frame_t> &batch_);
    void stop_sender ();

    const endpoint_uri_pair_t _endpoint;
    options_t _options;

    bool _plugged;
    session_base_t *_session;
    handle_t _handle;
    signaler_t _signaler;

    int _chid;
    int _peer_coid;
    const std::string _peer_routing_id;

    thread_t _reader_thread;
    bool _reader_started;

    thread_t _sender_thread;
    bool _sender_started;

    mutex_t _queue_sync;
    condition_variable_t _queue_space_cv;
    std::deque<frame_t> _queue;
    bool _signaled;
    bool _peer_dead;
    bool _terminating;

    mutex_t _send_sync;
    condition_variable_t _send_cv;
    condition_variable_t _send_drained_cv;
    std::deque<frame_t> _send_queue;
    //  Set by the sender thread on its way out, whatever the reason;
    //  terminate() drains against this flag.
    bool _sender_done;
    //  Set when the I/O thread found the send queue full and is
    //  holding a pulled frame in _pending_frame.
    bool _send_stalled;
    //  Set by the sender thread when it freed send-queue space while
    //  _send_stalled; consumed by in_event(), which resumes pulling.
    bool _output_resumed;
    bool _stop_sender;
    bool _has_pending;
    frame_t _pending_frame;

    //  True while a multipart message has been partially pushed to
    //  the session (the last pushed frame had MORE set).
    bool _input_incomplete;

    //  True while frames of a message that had to be abandoned
    //  mid-way (pipe-full reset) are still arriving and must be
    //  dropped up to its final frame.
    bool _input_dropping;

    ZMQ_NON_COPYABLE_NOR_MOVABLE (qnx_engine_t)
};
}

#endif

#endif
