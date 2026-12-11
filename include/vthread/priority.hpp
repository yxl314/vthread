#ifndef VTHREAD_INCLUDE_VTHREAD_PRIORITY_HPP
#define VTHREAD_INCLUDE_VTHREAD_PRIORITY_HPP

/**
 * \file priority.hpp
 * \brief Priority and submission status types.
 */

namespace vth {

/**
 * \brief Logical priority of a vthread or timer.
 */
enum class priority {
    low,    /**< Low priority. */
    normal, /**< Normal priority. */
    high    /**< High priority. */
};

/**
 * \brief Pool-level scheduling policy.
 */
enum class priority_policy {
    strict,  /**< Always prefer high, then normal, then low. */
    weighted,/**< Deterministic 8:4:1 rotation. */
    aging    /**< Promote old normal/low work after a threshold. */
};

/**
 * \brief Result of a try_submit operation.
 */
enum class post_status {
    accepted,        /**< The task was accepted. */
    rejected_full,   /**< The try-watermark was reached. */
    rejected_closed, /**< The vthread or runtime is closed. */
    rejected_used    /**< A once_vthread was already submitted. */
};

} // namespace vth

#endif // VTHREAD_INCLUDE_VTHREAD_PRIORITY_HPP
