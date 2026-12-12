/* SPDX-License-Identifier: MPL-2.0 */

#include "precompiled.hpp"

#if defined ZMQ_HAVE_QNX_TRANSPORT

#include "qnx_address.hpp"
#include "err.hpp"

#include <ctype.h>
#include <string.h>

zmq::qnx_address_t::qnx_address_t ()
{
}

zmq::qnx_address_t::~qnx_address_t ()
{
}

int zmq::qnx_address_t::resolve (const char *name_)
{
    const size_t len = name_ ? strlen (name_) : 0;
    if (len == 0 || len > 255) {
        errno = EINVAL;
        return -1;
    }
    for (size_t i = 0; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char> (name_[i]);
        if (c == '/' || isspace (c)) {
            errno = EINVAL;
            return -1;
        }
    }

    _name = name_;
    _endpoint = std::string ("qnx://") + _name;
    return 0;
}

int zmq::qnx_address_t::to_string (std::string &addr_) const
{
    if (_endpoint.empty ()) {
        addr_.clear ();
        return -1;
    }
    addr_ = _endpoint;
    return 0;
}

const std::string &zmq::qnx_address_t::name () const
{
    return _name;
}

#endif
