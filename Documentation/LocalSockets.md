# Command-Line Sockets Outside the App Root

If the app's root filesystem cannot host Unix domain sockets, set the environment variable
`MalterlibDistributedAppLocalSocketPrefix` to a directory on a filesystem that supports them. The socket
directory under the prefix takes its name from a hash of the expanded root path. If the socket path
including the enclave name is too long, the same directory name is used under `/tmp`. On Windows, the
fallback uses the current drive of the process that computes the socket path.

## Clients and enclaves

Without an enclave, command-line clients use the socket URL saved in the trust database. For an app
running in an enclave, configure its clients to resolve the same base and enclave socket paths as
the app. Clients use the base hostname to find the translation to the enclave socket. A relative path
such as `../sockets` can expand differently when the app and clients have different working directories.

## Several instances with one root

Instances that share a root must agree on the base socket URL for each transport. A long enclave name can
force just one instance to use `/tmp`. At startup that instance can remove the other instance's saved listener
as obsolete.

## Directory permissions

Protect the socket directory, the prefix and their ancestors against replacement by untrusted users.
On POSIX, use a prefix owned by a trusted user. Set the sticky bit if untrusted users can write to the prefix.
The app checks ownership and sets the read, write, and execute bits to `0711` on the socket directory
and on any missing parents it creates. Create the prefix yourself if apps of several accounts use it: a
prefix that an app creates, also on Windows, only lets the account of that app add directories.
Existing parents and inherited ACLs go unchecked. Make sure the ACLs grant no write access to untrusted users.
On Windows the app checks neither ownership nor permissions. Restrict writes to trusted users, including
when the socket directory is under `/tmp`.
