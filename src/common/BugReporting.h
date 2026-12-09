#ifndef BUGREPORTING_H
#define BUGREPORTING_H

class Session;

/**
 * @brief Opens issue on Cutter's github page
 * with current file and system information.
 */
void openIssue(Session *session);

#endif // BUGREPORTING_H
