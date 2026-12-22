# UOpenGolf shared accounts

UOpenGolf uses the existing OGolf native Auth0 application and player API. Signing
in with the same tenant identity resolves the same PostgreSQL player record,
club statistics and shot history. The game communicates with the HTTPS API;
database credentials remain on the server.

## Reusable plugin

`Plugins/OpenGolfOnline` owns QR device authorization, system-browser PKCE sign-in,
account creation, secure session restore, rotating refresh tokens, logout,
restricted HTTPS requests, cached profiles and the account-bound upload queue.
It has no dependency on UOpenGolf, the launch monitor, physics or map content.
Configuration is supplied by the host project's `DefaultGame.ini`.

The plugin also supplies an optional Slate account/profile panel and the existing
OGolf player API operations: profile sync/read/update, range-shot upload, per-club
averages/history and deletion. Its [integration guide](../Plugins/OpenGolfOnline/Docs/Integration.md)
explains how another Unreal project can use it. Public configuration is separate
from credentials. No client secret is shipped with a native application.

The UOpenGolf adapter interprets launch-monitor measurements and simulation
results. It captures the account, club and save preference at strike, correlates
late club data, excludes replays and interrupted/safety-stopped shots, and sends
completed Range-mode shots. Local F9 replay recording remains independent.

## Screens and data

The home and pause menus share a header: **UOPEN GOLF**, an account icon and a cog. The
launch-monitor status is in Settings › Launch Monitor. While signed out the account icon is a login symbol that
opens **Settings › Player**; while signed in it is the logout icon. The cog is the only
way into Settings. Settings › Player holds the account: while signed out, **Sign In**
and **Create Account** side by side and no profile options; while signed in, the
member-since date, display-name editing and **Shot history › View**, with no sign-in,
account-creation or "Try again" controls. While a saved session is being restored or
the profile is loading, the account block reads "Loading your account…". Auth0's
hosted page retains the existing OGolf application name.

While signed out, the home page shows a QR code under **Exit**, and every Settings page
shows one under the last category (**Data & system**). Each is captioned **Sign-In** with
the short code the phone asks the player to compare. It needs no button: the code is
requested when the home page or Settings shows it,
polled while it is on screen, replaced when it expires or is declined, and removed at
sign-in. Offline, the square reads "QR code unavailable. Retrying…".

**Sign In** and **Create Account** open the login page in this computer's browser. The
request always carries `prompt=login`, so the page asks for credentials even when the
browser is still logged in to Auth0; that is what lets a player sign out and sign in as
someone else. A QR sign-in uses the account the phone's browser is logged in to, which
the game cannot change.

Shot history lists club averages from longest to shortest carry: ball speed, carry,
total and shot count per club. Carry is the server's `avg_carry_yd`; the API has no
speed or total average, so the game computes those from each club's shot history
(newest 200 shots, carry plus signed roll for total), one club at a time after the
list loads. A club is fetched again only when its shot count changes. Club abbreviations
include **DR**, **7i**, and **PW**. Select a club to see its shots, delete a shot with
confirmation, or export a pipe-delimited CSV. Shot times and member-since dates use
the computer's local time. CSV exports keep the API's UTC times. Statistics use the existing 90-day window and history limit of
200 shots. Pending and rejected upload counts are not shown. Each **View** opens on
freshly loaded club averages. The history filter does not change the club selected
for the next shot. The upper-left club selector opens a drawer of available clubs. Tab still changes the next shot's club. Recording (**F9** or the HUD's
record icon) decides whether shots are saved: while recording and signed in, eligible
range shots are queued for the online profile as well as written locally. There is no
separate save-to-profile setting; an older player file's `save_to_profile` value is ignored. The current server excludes lob wedge
and putter from cloud range statistics; both remain selectable for play.

Shot JSON matches the existing API fields and units: carry and signed roll in
yards, launch speed in mph, angles in degrees and spin in rpm. Missing or invalid
measurements remain null. A shot retains its generated UUID across retries.
UOpenGolf identifies its course as `uopengolf-range`. No database migration is needed.

## Session and local storage

Access tokens stay in memory. Refresh tokens use Linux Secret Service or Windows
Credential Manager under the UOpenGolf storage name, independently of OGolf's
credentials. Concurrent refresh requests share one operation. Rotated tokens are
saved before subsequent identity requests. Session versions prevent late work
from restoring a signed-out session or changing a replacement account.

The API validates JWT signature, issuer, audience, expiry and authorized client;
player ownership is determined from the authenticated subject. The local account
hash only separates cached queues and never grants access. The plugin does not
trust cached profile data as a login credential or send ID tokens to the API.

The profile and pending shots are stored under the platform's user settings
folder in `UOpenGolf/Online/player.json`, without credentials. Writes replace the
file atomically; Linux files are private to the current user. A shot saved or uploaded
is written on a worker thread, in order: while one write runs, only the newest queue
waits for it. A write that must be on disk first (before a history deletion, at sign-in
and sign-out, and when the game closes) waits for the worker. An unreadable file
is preserved with a `.corrupt-…` suffix. The queue holds up to 5,000 shots and sends
batches of at most 100. Network failures and rate limits keep pending data; invalid
batches are divided to isolate rejected records. Switching accounts clears the
old queue, while a same-account reconnect keeps it. Explicit logout clears local
identity and queued data, attempts a final batch upload and revokes the refresh
token. Before any of that it writes a `signed-out` marker beside `player.json`. While the
marker exists, startup never restores a saved session, even if the credential store
could not delete the token. The next successful explicit sign-in removes it. If the
marker cannot be written, logout stops and says so, rather than leaving a session that
would come back at the next start. If it cannot be removed after a sign-in, the session
works but is not restored automatically, and the page says so. Deletion is available once active uploads finish. Before the request, the client saves the queue with the selected shots removed. A failed request restores those entries. All three delete actions send shot IDs to `POST /me/range-shots/delete`. Bulk actions first collect IDs from the existing 90-day club history queries.

The main account restores after restart for both browser and QR sign-in. The game retries temporary credential-store failures and finishes an outstanding credential write when it closes. If secure storage stays unavailable, the session lasts until the game closes. Guests added through **Join by QR** keep their own sign-ins in memory across course changes. Typing a new name on a player card saves it to that golfer’s online profile when they press Enter or click away. Local write failures are surfaced and
retried. Offline gameplay remains available.

## Reference and validation

The reference is the maintainer's OGolf implementation at revision `41ada2d` and
the adjacent Spring/Node player API contracts. No backend deployment or database
schema was changed by this implementation.

Validation results and remaining platform/manual acceptance checks are recorded
in [Phase status](PhasesStatus.md). The native app's live device-authorization
request has returned HTTP 200 over verified TLS. That probe does not establish
that a player has completed login or that cross-game reads/writes have been
accepted against a real account.

## Manual-shot permission

Manual/replay shots require the exact Auth0 API permission `ogolf:admin`.
Create it on the configured API, enable RBAC and **Add Permissions in the Access Token**,
and assign it only to intended administrators (directly or via a role).
QR and browser sign-in use the same permission check after identity acceptance.
Renew the token or sign in again after changing assignments. Cached profiles do not
grant this permission, and expired tokens disable manual shots. Non-admins and
signed-out players can enter play but must connect a launch monitor to hit shots.

Data settings provide separate application diagnostic and local shot recording
directories. Clearing a directory restores its default. Diagnostic levels are Off,
Errors, Warnings, Info (default), and Debug. Engine startup/crash logs remain managed
by Unreal. Basic recordings contain ball data and metadata; Full (default) also
includes club readings and simulation results. These settings do not change online
shot uploads or move existing files.

In Settings > Player, click the display name and type to change it; there is no edit button. Enter, or moving
focus off the field, saves the name to the online profile; Escape puts the saved name
back. A name being typed survives page rebuilds and is cleared when the account
changes. A failed save keeps the typed name, and Enter tries again. The profile shows `admin` only while the current access token
has the exact `ogolf:admin` permission.
