/* SPDX-License-Identifier: MPL-2.0 */

#ifndef __ZMQ_QNX_ADDRESS_HPP_INCLUDED__
#define __ZMQ_QNX_ADDRESS_HPP_INCLUDED__

#if defined ZMQ_HAVE_QNX_TRANSPORT

#include <string>

#include "macros.hpp"

namespace zmq
{
class qnx_address_t
{
  public:
    qnx_address_t ();
    ~qnx_address_t ();

    //  Resolve a qnx:// endpoint name. The name is registered in the
    //  local QNX name namespace (visible as /dev/name/local/<name>),
    //  so it must be a single namespace component: non-empty, at most
    //  255 characters, and free of '/' and whitespace.
    int resolve (const char *name_);

    //  The opposite to resolve()
    int to_string (std::string &addr_) const;

    //  The bare endpoint name, as passed to name_attach/name_open.
    const std::string &name () const;

  private:
    std::string _name;
    std::string _endpoint;

    ZMQ_NON_COPYABLE_NOR_MOVABLE (qnx_address_t)
};
}

#endif

#endif
