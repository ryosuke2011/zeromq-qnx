/* SPDX-License-Identifier: MPL-2.0 */

#include "precompiled.hpp"

#if defined ZMQ_HAVE_QNX_TRANSPORT

#include "qnx_engine.hpp"
#include "qnx_transport.hpp"
#include "session_base.hpp"
#include "socket_base.hpp"
#include "err.hpp"

#include <string.h>
#include <pthread.h>
#include <sys/neutrino.h>

zmq::qnx_engine_t::qnx_engine_t (const options_t &options_,
                                 int chid_,
                                 int peer_coid_,
                                 const std::string &peer_routing_id_,
                                 const endpoint_uri_pair_t &endpoint_) :
    _endpoint (endpoint_),
    _options (options_),
    _plugged (false),
    _session (NULL),
    _handle (static_cast<handle_t> (NULL)),
    _chid (chid_),
    _peer_coid (peer_coid_),
    _peer_routing_id (peer_routing_id_),
    _reader_started (false),
    _sender_started (false),
    _signaled (false),
    _peer_dead (false),
    _terminating (false),
    _sender_done (false),
    _send_stalled (false),
    _output_resumed (false),
    _stop_sender (false),
    _has_pending (false),
    _input_incomplete (false),
    _input_dropping (false)
{
}

zmq::qnx_engine_t::~qnx_engine_t ()
{
    zmq_assert (!_plugged);
    if (_peer_coid != -1) {
        ConnectDetach (_peer_coid);
    }
    if (_chid != -1) {
        ChannelDestroy (_chid);
    }
}

void zmq::qnx_engine_t::plug (io_thread_t *io_thread_,
                              session_base_t *session_)
{
    zmq_assert (!_plugged);
    _plugged = true;

    zmq_assert (!_session);
    zmq_assert (session_);
    _session = session_;

    io_object_t::plug (io_thread_);
    _handle = add_fd (_signaler.get_fd ());

    //  The handshake completed before this engine was created, so the
    //  session-visible parts of it happen here, mirroring
    //  stream_engine_base_t::mechanism_ready: present the peer's
    //  routing id to the pipe, and the connect notification if the
    //  socket asked for one.
    if (_options.recv_routing_id) {
        msg_t routing_id;
        int rc = routing_id.init_size (_peer_routing_id.size ());
        errno_assert (rc == 0);
        if (!_peer_routing_id.empty ()) {
            memcpy (routing_id.data (), _peer_routing_id.data (),
                    _peer_routing_id.size ());
        }
        routing_id.set_flags (msg_t::routing_id);
        rc = _session->push_msg (&routing_id);
        if (rc == 0) {
            _session->flush ();
        } else {
            //  As in mechanism_ready: an EAGAIN here means the pipe
            //  is being shut down; bail out of the routing-id set.
            const int rc2 = routing_id.close ();
            errno_assert (rc2 == 0);
            errno_assert (errno == EAGAIN);
            return;
        }
    }

    if (_options.router_notify & ZMQ_NOTIFY_CONNECT) {
        msg_t connect_notification;
        connect_notification.init ();
        const int rc = _session->push_msg (&connect_notification);
        if (rc == 0) {
            _session->flush ();
        } else {
            const int rc2 = connect_notification.close ();
            errno_assert (rc2 == 0);
            errno_assert (errno == EAGAIN);
            return;
        }
    }

    set_pollin (_handle);

    //  The sender thread runs before the first pull so that frames
    //  restart_output() queues are drained from the start.
    _sender_thread.start (&qnx_engine_t::sender_thread_entry, this,
                          "qnx-sender");
    _sender_started = true;

    //  Arm the session pipe: the first pull marks the pipe's reader
    //  inactive when it finds nothing, which is what makes later
    //  socket writes generate activate_read notifications (and thus
    //  restart_output calls). udp_engine_t::plug does the same.
    restart_output ();

    _reader_thread.start (&qnx_engine_t::reader_thread_entry, this,
                          "qnx-engine");
    _reader_started = true;
}

void zmq::qnx_engine_t::terminate ()
{
    zmq_assert (_plugged);
    _plugged = false;

    rm_fd (_handle);
    _handle = static_cast<handle_t> (NULL);

    io_object_t::unplug ();

    //  Frames already pulled from the session pipe are this
    //  engine's responsibility: the session's linger accounting
    //  considers a message sent once the engine has pulled it, so
    //  teardown must not overtake the sender thread. Wait until
    //  the send queue and the pending slot have drained, or until
    //  the sender thread is gone (a dead peer makes its sends
    //  fail and ends it). Without this drain, closing a stream
    //  sender silently drops the tail of its send queue - the
    //  wave-1 engine could not lose frames this way because its
    //  sends were synchronous with the pull.
    if (_sender_started) {
        while (true) {
            if (_has_pending && try_enqueue_send (_pending_frame)) {
                _has_pending = false;
            }
            scoped_lock_t lock (_send_sync);
            if ((_send_queue.empty () && !_has_pending)
                || _sender_done) {
                break;
            }
            _send_drained_cv.wait (&_send_sync, 50);
        }
    }

    stop_reader ();
    stop_sender ();

    if (_peer_coid != -1) {
        ConnectDetach (_peer_coid);
        _peer_coid = -1;
    }
    if (_chid != -1) {
        //  stop_reader already destroyed the channel to wake the
        //  reader thread; this is the no-reader fallback.
        ChannelDestroy (_chid);
        _chid = -1;
    }

    delete this;
}

void zmq::qnx_engine_t::stop_reader ()
{
    {
        scoped_lock_t lock (_queue_sync);
        _terminating = true;
        _queue_space_cv.broadcast ();
    }
    if (_reader_started) {
        //  Destroying the channel aborts the reader's MsgReceive.
        //  The reader may also be holding an rcvid while waiting for
        //  queue space; the _terminating flag plus the condition
        //  variable broadcast above cover that path.
        if (_chid != -1) {
            ChannelDestroy (_chid);
            _chid = -1;
        }
        _reader_thread.stop ();
        _reader_started = false;
    }
}

void zmq::qnx_engine_t::stop_sender ()
{
    {
        scoped_lock_t lock (_send_sync);
        _stop_sender = true;
        _send_cv.broadcast ();
    }
    if (_sender_started) {
        //  A sender blocked in MsgSendv rendezvous is released by
        //  detaching the coid it sends on: the pending send fails
        //  with EBADF and the thread sees _stop_sender and exits
        //  (probe: probe/probe_send_unblock.c case 1, measured in
        //  logs/probe_send_unblock-2026-12-11.log).
        if (_peer_coid != -1) {
            ConnectDetach (_peer_coid);
            _peer_coid = -1;
        }
        _sender_thread.stop ();
        _sender_started = false;
    }
}

bool zmq::qnx_engine_t::is_terminating ()
{
    scoped_lock_t lock (_queue_sync);
    return _terminating;
}

bool zmq::qnx_engine_t::sender_stopping ()
{
    scoped_lock_t lock (_send_sync);
    return _stop_sender;
}

void zmq::qnx_engine_t::set_peer_dead ()
{
    {
        scoped_lock_t lock (_queue_sync);
        _peer_dead = true;
    }
    poke ();
}

void zmq::qnx_engine_t::poke ()
{
    bool send = false;
    {
        scoped_lock_t lock (_queue_sync);
        if (!_signaled) {
            _signaled = true;
            send = true;
        }
    }
    if (send) {
        _signaler.send ();
    }
}

bool zmq::qnx_engine_t::enqueue_frame_noreply (const frame_t &frame_)
{
    scoped_lock_t lock (_queue_sync);
    while (_queue.size () >= queue_capacity && !_terminating) {
        _queue_space_cv.wait (&_queue_sync, 100);
    }
    if (_terminating) {
        return false;
    }
    _queue.push_back (frame_);
    return true;
}

bool zmq::qnx_engine_t::enqueue_frame (const frame_t &frame_, int rcvid_)
{
    const bool ok = enqueue_frame_noreply (frame_);
    if (!ok) {
        //  Engine is going away; release the blocked sender with an
        //  error instead of leaving it in rendezvous forever.
        MsgError (rcvid_, EPIPE);
    }
    return ok;
}

bool zmq::qnx_engine_t::read_payload (const qnx_rx_t &rx_,
                                      std::string &out_)
{
    out_.assign (rx_.stage, rx_.staged);
    if (rx_.header.length > rx_.staged) {
        const size_t rest = rx_.header.length - rx_.staged;
        out_.resize (rx_.header.length);
        const ssize_t nread =
          MsgRead (rx_.rcvid, &out_[rx_.staged], rest,
                   static_cast<int> (qnx_stage_size));
        if (nread < 0 || static_cast<size_t> (nread) != rest) {
            return false;
        }
    } else if (rx_.header.length < rx_.staged) {
        out_.resize (rx_.header.length);
    }
    return true;
}

void zmq::qnx_engine_t::reader_thread_entry (void *arg_)
{
    static_cast<qnx_engine_t *> (arg_)->reader_loop ();
}

void zmq::qnx_engine_t::reader_loop ()
{
    //  ZMQ_QNX_PRIORITY: pin the reader thread above (or below) the
    //  process default. Best effort, as documented for the option.
    if (_options.qnx_priority > 0) {
        pthread_setschedprio (pthread_self (), _options.qnx_priority);
    }

    while (true) {
        qnx_rx_t rx;
        const int rc = qnx_recv_header (_chid, &rx);
        if (rc == -1) {
            if (is_terminating ()) {
                break;
            }
            //  The channel itself broke; indistinguishable from a
            //  dead peer from here.
            set_peer_dead ();
            break;
        }
        if (rx.rcvid == 0) {
            if (rx.pulse.code == _PULSE_CODE_DISCONNECT) {
                //  The peer process detached its coid to our
                //  channel: it exited, crashed or was killed. This
                //  is the transport's death detection - no
                //  heartbeats, no timeouts.
                set_peer_dead ();
                break;
            }
            continue;
        }

        if (rx.msglen < sizeof (qnx_wire_header_t)
            || rx.header.length != rx.msglen - sizeof (qnx_wire_header_t)) {
            MsgError (rx.rcvid, EPROTO);
            continue;
        }

        if (rx.header.type == qnx_msg_data) {
            frame_t frame;
            frame.more = (rx.header.flags & qnx_flag_more) != 0;
            if (!read_payload (rx, frame.data)) {
                MsgError (rx.rcvid, EIO);
                continue;
            }
            if (!enqueue_frame (frame, rx.rcvid)) {
                break;
            }
            MsgReply (rx.rcvid, 0, NULL, 0);
            poke ();
            continue;
        }

        if (rx.header.type == qnx_msg_batch) {
            std::string payload;
            if (!read_payload (rx, payload)) {
                MsgError (rx.rcvid, EIO);
                continue;
            }
            //  Wave 4: validate, reply, then enqueue. The container
            //  is uint32 count, then per frame a uint32 flags word,
            //  a uint32 length and the payload. Pass 1 walks the
            //  container with the same bounds checks as before and
            //  records each frame's slice - no payload copies. Any
            //  inconsistency rejects the whole batch with EPROTO,
            //  exactly as before, and before any reply. Once the
            //  container is known-good, every byte the sender sent
            //  is already in this local buffer, so the sender is
            //  released immediately (pass 2); the per-frame copies
            //  and queueing (pass 3) then overlap with the sender
            //  preparing its next batch instead of extending the
            //  rendezvous. The frame stream the session sees is
            //  identical to the DATA form's and to the previous
            //  BATCH handling: same frames, same order, same
            //  queue-full backpressure (the next MsgSend simply
            //  waits in the kernel until this loop receives it).
            struct frame_slice_t
            {
                uint32_t flags;
                uint32_t offset;
                uint32_t length;
            };
            frame_slice_t slices[qnx_batch_max_frames];
            const char *p = payload.data ();
            const char *const end = p + payload.size ();
            uint32_t count = 0;
            bool malformed = payload.size () < sizeof (uint32_t);
            if (!malformed) {
                memcpy (&count, p, sizeof (count));
                p += sizeof (count);
                malformed = count < 2 || count > qnx_batch_max_frames;
            }
            for (uint32_t i = 0; !malformed && i < count; ++i) {
                uint32_t flags = 0;
                uint32_t length = 0;
                if (static_cast<size_t> (end - p)
                    < 2 * sizeof (uint32_t)) {
                    malformed = true;
                    break;
                }
                memcpy (&flags, p, sizeof (flags));
                memcpy (&length, p + sizeof (flags), sizeof (length));
                p += 2 * sizeof (uint32_t);
                if (static_cast<size_t> (end - p) < length) {
                    malformed = true;
                    break;
                }
                slices[i].flags = flags;
                slices[i].offset =
                  static_cast<uint32_t> (p - payload.data ());
                slices[i].length = length;
                p += length;
            }
            if (!malformed && p != end) {
                malformed = true;
            }
            if (malformed) {
                MsgError (rx.rcvid, EPROTO);
                continue;
            }
            MsgReply (rx.rcvid, 0, NULL, 0);
            bool enqueued = true;
            for (uint32_t i = 0; i < count; ++i) {
                frame_t frame;
                frame.more = (slices[i].flags & qnx_flag_more) != 0;
                frame.data.assign (payload.data () + slices[i].offset,
                                   slices[i].length);
                if (!enqueue_frame_noreply (frame)) {
                    enqueued = false;
                    break;
                }
            }
            if (!enqueued) {
                //  Engine is going away. The sender already has
                //  its reply; the session is being torn down, so
                //  there is nothing further to release.
                break;
            }
            poke ();
            continue;
        }

        MsgError (rx.rcvid, EPROTO);
    }
}

bool zmq::qnx_engine_t::try_enqueue_send (const frame_t &frame_)
{
    scoped_lock_t lock (_send_sync);
    if (_send_queue.size () >= send_queue_capacity) {
        _send_stalled = true;
        return false;
    }
    _send_stalled = false;
    const bool was_empty = _send_queue.empty ();
    _send_queue.push_back (frame_);
    if (was_empty) {
        _send_cv.broadcast ();
    }
    return true;
}

void zmq::qnx_engine_t::sender_thread_entry (void *arg_)
{
    static_cast<qnx_engine_t *> (arg_)->sender_loop ();
}

void zmq::qnx_engine_t::sender_loop ()
{
    //  ZMQ_QNX_PRIORITY applies to both engine threads: the sender
    //  is the thread that lends its priority to the peer's reader
    //  across the rendezvous. Best effort, as for the reader.
    if (_options.qnx_priority > 0) {
        pthread_setschedprio (pthread_self (), _options.qnx_priority);
    }

    while (true) {
        std::deque<frame_t> batch;
        bool poke_io = false;
        {
            scoped_lock_t lock (_send_sync);
            while (_send_queue.empty () && !_stop_sender) {
                _send_cv.wait (&_send_sync, 100);
            }
            if (_stop_sender) {
                break;
            }
            //  Gather whatever is already queued, up to the batch
            //  limits; never wait for more. A busy stream therefore
            //  amortizes one rendezvous over many frames, while a
            //  request/reply exchange still finds a queue of one
            //  and goes out immediately, in the wave-1 DATA form.
            size_t payload = 0;
            while (!_send_queue.empty ()
                   && batch.size () < qnx_batch_max_frames) {
                const frame_t &front = _send_queue.front ();
                if (!batch.empty ()
                    && payload + front.data.size ()
                         > qnx_batch_max_payload) {
                    break;
                }
                payload += front.data.size ();
                batch.push_back (front);
                _send_queue.pop_front ();
            }
            if (_send_stalled
                && _send_queue.size () < send_queue_capacity) {
                _output_resumed = true;
                poke_io = true;
            }
            //  Wake a terminate() that is draining the queue.
            _send_drained_cv.broadcast ();
        }
        if (poke_io) {
            poke ();
        }

        int rc = 0;
        if (batch.size () == 1) {
            const frame_t &frame = batch.front ();
            rc = send_frame (frame.data.data (), frame.data.size (),
                             frame.more);
        } else if (!batch.empty ()) {
            rc = send_batch (batch);
        }
        if (rc != 0) {
            //  A failed rendezvous means the peer is gone or the
            //  connection was detached under us by stop_sender();
            //  only the former is an error worth reporting, through
            //  the same path the disconnect pulse uses.
            if (sender_stopping () || is_terminating ()) {
                break;
            }
            set_peer_dead ();
            break;
        }
    }

    {
        scoped_lock_t lock (_send_sync);
        _sender_done = true;
        _send_drained_cv.broadcast ();
    }
}

int zmq::qnx_engine_t::send_frame (const void *data_,
                                   size_t size_,
                                   bool more_)
{
    qnx_wire_header_t header;
    header.type = qnx_msg_data;
    header.flags = more_ ? qnx_flag_more : 0;
    header.length = static_cast<uint32_t> (size_);

    iov_t siov[2];
    SETIOV (&siov[0], &header, sizeof (header));
    SETIOV (&siov[1], const_cast<void *> (data_), size_);
    iov_t riov;
    char reply_sink;
    SETIOV (&riov, &reply_sink, 0);

    //  Blocks in rendezvous until the peer's reader thread has the
    //  frame; a dead peer fails the send (ESRCH) instead of leaving
    //  a half-open connection behind.
    return MsgSendv (_peer_coid, siov, 2, &riov, 1);
}

int zmq::qnx_engine_t::send_batch (const std::deque<frame_t> &batch_)
{
    //  Wave 3: the batch container goes out as a scatter/gather
    //  list instead of a marshalled copy. The wire bytes are
    //  identical to wave 2 - header, uint32 count, then per frame
    //  a flags word, a length word and the payload - but the
    //  payloads are sent in place from the queued frames, so the
    //  send side performs no allocation and no memcpy for them.
    //  The count/flags/length words live in a stack array for the
    //  duration of the rendezvous. (Measured against wave 2 under
    //  the §6 harness; see RESULTS.md.)
    const uint32_t count = static_cast<uint32_t> (batch_.size ());
    uint32_t meta[1 + 2 * qnx_batch_max_frames];
    meta[0] = count;

    size_t total = sizeof (uint32_t);
    for (std::deque<frame_t>::const_iterator it = batch_.begin ();
         it != batch_.end (); ++it) {
        total += 2 * sizeof (uint32_t) + it->data.size ();
    }

    qnx_wire_header_t header;
    header.type = qnx_msg_batch;
    header.flags = 0;
    header.length = static_cast<uint32_t> (total);

    iov_t siov[2 + 2 * qnx_batch_max_frames];
    SETIOV (&siov[0], &header, sizeof (header));
    SETIOV (&siov[1], &meta[0], sizeof (uint32_t));
    size_t n = 2;
    size_t m = 1;
    for (std::deque<frame_t>::const_iterator it = batch_.begin ();
         it != batch_.end (); ++it) {
        meta[m] = it->more ? qnx_flag_more : 0;
        meta[m + 1] = static_cast<uint32_t> (it->data.size ());
        SETIOV (&siov[n], &meta[m], 2 * sizeof (uint32_t));
        ++n;
        SETIOV (&siov[n], const_cast<char *> (it->data.data ()),
                it->data.size ());
        ++n;
        m += 2;
    }
    iov_t riov;
    char reply_sink;
    SETIOV (&riov, &reply_sink, 0);

    return MsgSendv (_peer_coid, siov, static_cast<int> (n), &riov, 1);
}

void zmq::qnx_engine_t::restart_output ()
{
    while (true) {
        if (_has_pending) {
            if (!try_enqueue_send (_pending_frame)) {
                //  Send queue still full; the sender thread pokes
                //  us when it frees space, and in_event() retries.
                return;
            }
            _has_pending = false;
        }

        msg_t msg;
        if (_session->pull_msg (&msg) != 0) {
            return;
        }
        if (msg.is_routing_id ()) {
            //  Addressing frame for router-family sockets. The
            //  connection is point-to-point, so the id can only be
            //  the peer's; consume it like the ZMTP mechanisms do.
            const int rc = msg.close ();
            errno_assert (rc == 0);
            continue;
        }

        frame_t frame;
        frame.more = (msg.flags () & msg_t::more) != 0;
        if (msg.is_subscribe () || msg.is_cancel ()) {
            //  Subscriptions cross the wire in the ZMTP form - a
            //  leading 0x01 (subscribe) or 0x00 (cancel) byte
            //  before the topic - which is the form the receiving
            //  xpub machinery accepts from a plain data frame.
            //  Flattening the flagged msg_t to its topic bytes
            //  alone loses the subscribe/cancel semantics entirely:
            //  the peer never registers a subscription and a PUB
            //  socket delivers nothing (transport test case 5).
            frame.data.resize (msg.size () + 1);
            frame.data[0] = msg.is_subscribe () ? '\x01' : '\x00';
            if (msg.size () > 0) {
                memcpy (&frame.data[1], msg.data (), msg.size ());
            }
        } else {
            frame.data.assign (static_cast<const char *> (msg.data ()),
                               msg.size ());
        }
        const int rc = msg.close ();
        errno_assert (rc == 0);

        if (!try_enqueue_send (frame)) {
            //  Hold the pulled frame in the pending slot rather
            //  than blocking the I/O thread in rendezvous; the
            //  session pipe's HWM accounting is the backpressure
            //  from here on.
            _pending_frame = frame;
            _has_pending = true;
            return;
        }
    }
}

void zmq::qnx_engine_t::in_event ()
{
    //  The signaler is only a wakeup; the queues are the source of
    //  truth. recv_failable because restart_input() calls us
    //  directly, with no signal necessarily pending.
    _signaler.recv_failable ();
    {
        scoped_lock_t lock (_queue_sync);
        _signaled = false;
    }

    //  The sender thread may have freed send-queue space while the
    //  I/O thread was stalled on a full queue; resume pulling.
    {
        bool resume = false;
        {
            scoped_lock_t lock (_send_sync);
            if (_output_resumed) {
                _output_resumed = false;
                resume = true;
            }
        }
        if (resume) {
            restart_output ();
        }
    }

    while (true) {
        frame_t frame;
        bool have_frame = false;
        bool dead = false;
        {
            scoped_lock_t lock (_queue_sync);
            if (!_queue.empty ()) {
                frame = _queue.front ();
                _queue.pop_front ();
                _queue_space_cv.broadcast ();
                have_frame = true;
            }
            dead = _peer_dead;
        }
        if (!have_frame) {
            _session->flush ();
            if (dead) {
                error (connection_error);
            }
            return;
        }

        if (_input_dropping) {
            //  Frames of an abandoned message: drop up to and
            //  including its final frame.
            if (!frame.more) {
                _input_dropping = false;
            }
            continue;
        }

        msg_t msg;
        int rc = msg.init_size (frame.data.size ());
        errno_assert (rc == 0);
        if (!frame.data.empty ()) {
            memcpy (msg.data (), frame.data.data (), frame.data.size ());
        }
        if (frame.more) {
            msg.set_flags (msg_t::more);
        }

        rc = _session->push_msg (&msg);
        const int push_errno = errno;
        const int rc2 = msg.close ();
        errno_assert (rc2 == 0);
        if (rc != 0) {
            errno_assert (push_errno == EAGAIN);
            if (_input_incomplete) {
                //  Mid-message pipe-full: the partial message in
                //  the pipe is unusable. Reset the session and drop
                //  the rest of this message, keeping the frame
                //  stream aligned at the next message boundary -
                //  the same recovery udp_engine_t performs. The
                //  failed frame itself is dropped as well; if it
                //  was not the final frame, the remainder of the
                //  message is dropped as it arrives.
                _session->reset ();
                _input_incomplete = false;
                _input_dropping = frame.more;
                _session->flush ();
                continue;
            }
            //  At a message boundary: keep the frame for the next
            //  restart_input() instead of dropping it.
            {
                scoped_lock_t lock (_queue_sync);
                _queue.push_front (frame);
            }
            _session->flush ();
            return;
        }
        _input_incomplete = frame.more;
    }
}

bool zmq::qnx_engine_t::restart_input ()
{
    in_event ();
    return true;
}

void zmq::qnx_engine_t::error (error_reason_t reason_)
{
    zmq_assert (_session);
    _session->get_socket ()->event_disconnected (_endpoint, _chid);
    _session->flush ();
    //  The qnx:// handshake always completes before the engine is
    //  created, so the session is told the connection was fully
    //  established (this is what enables reconnect on the active
    //  side and teardown on the passive side).
    _session->engine_error (true, reason_);
    terminate ();
}

const zmq::endpoint_uri_pair_t &zmq::qnx_engine_t::get_endpoint () const
{
    return _endpoint;
}

#endif
