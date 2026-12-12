#!/bin/bash
# Serves the built web Chop (Tools/build_web.sh) on http://127.0.0.1:8792 with the cross-origin isolation headers its
# threads need (a real host gets them from coi.js, a service worker).
set -euo pipefail
WEB="${CHOP_WEB_BUILD_DIR:-$HOME/Library/Caches/NY Builds/ChopWeb}"
exec python3 -I - "$WEB/site" <<'PY'
import http.server, sys, os
os.chdir(sys.argv[1])
class H(http.server.SimpleHTTPRequestHandler):
    def end_headers(self):
        self.send_header('Cross-Origin-Opener-Policy', 'same-origin')
        self.send_header('Cross-Origin-Embedder-Policy', 'require-corp')
        self.send_header('Cache-Control', 'no-cache')
        super().end_headers()
print('Chop for the web: http://127.0.0.1:8792/', flush=True)
http.server.ThreadingHTTPServer(('127.0.0.1', 8792), H).serve_forever()
PY
