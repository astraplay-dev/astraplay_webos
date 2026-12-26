#!/usr/bin/env python3
"""Serves one folder to a TV and prints what the TV asks for.

Every request is printed with its query and all its headers. With --token a
request without it gets 403. Range headers are printed but ignored: the answer
is always the whole file.

    python3 serve.py --bind 192.168.1.10 --port 8000 --token abc stream/

A test server for your own network, not for the internet: what it prints can
hold tokens. It needs Python 3.8 or later and nothing else.
"""

import argparse
import functools
import http.server
import os
import urllib.parse

PLAYLISTS = (".m3u8", ".mpd")


def printable(text):
    """A request must not send control characters to the terminal."""
    return "".join(c if c.isprintable() else ascii(c)[1:-1] for c in text)


class Handler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {
        **http.server.SimpleHTTPRequestHandler.extensions_map,
        ".m3u8": "application/vnd.apple.mpegurl",
        ".mpd": "application/dash+xml",
        ".ts": "video/mp2t",
        ".m4s": "video/iso.segment",
        ".mp4": "video/mp4",
        ".vtt": "text/vtt",
    }

    def __init__(self, *args, token, token_everywhere, **kwargs):
        self.token = token
        self.token_everywhere = token_everywhere
        super().__init__(*args, **kwargs)

    def send_head(self):  # Used by GET and HEAD.
        path, _, query = self.path.partition("?")
        lines = [f"{self.command} {path}", f"  query: {query or '(none)'}"]
        lines += [f"  {name}: {value}" for name, value in self.headers.items()]
        print("\n".join(printable(line) for line in lines), flush=True)

        file = self.translate_path(self.path)
        if not self.is_inside(file):
            self.send_error(404)
            return None
        if self.token is not None and self.needs_token(file):
            given = urllib.parse.parse_qs(query).get("token", [])
            if given != [self.token]:
                self.send_error(403, "token missing or wrong")
                return None
        return super().send_head()

    def is_inside(self, file):
        """translate_path() drops ".."; this also stops links that lead outside."""
        root = os.path.realpath(self.directory)
        try:
            real = os.path.realpath(file)
        except ValueError:  # A null character.
            return False
        return real == root or real.startswith(os.path.join(root, ""))

    def needs_token(self, file):
        return self.token_everywhere or not file.lower().endswith(PLAYLISTS)

    def log_message(self, format, *args):  # The status line of each answer.
        print("  -> " + printable(format % args), flush=True)


def main():
    parser = argparse.ArgumentParser(
        description="Serve a folder, print every request, optionally ask for a token."
    )
    parser.add_argument("folder", help="the only folder that is served")
    parser.add_argument(
        "--bind",
        default="127.0.0.1",
        metavar="ADDRESS",
        help="this computer's address in the TV's network (default: only this computer)",
    )
    parser.add_argument("--port", type=int, default=8000)
    parser.add_argument(
        "--token",
        help="answer 403 to every request without ?token=TOKEN, except playlists",
    )
    parser.add_argument(
        "--token-everywhere",
        action="store_true",
        help="with --token: also for playlists",
    )
    options = parser.parse_args()
    if not os.path.isdir(options.folder):
        parser.error(f"not a folder: {options.folder}")
    if options.token_everywhere and options.token is None:
        parser.error("--token-everywhere needs --token")

    handler = functools.partial(
        Handler,
        directory=os.path.abspath(options.folder),
        token=options.token,
        token_everywhere=options.token_everywhere,
    )
    with http.server.ThreadingHTTPServer((options.bind, options.port), handler) as server:
        print(f"http://{options.bind}:{server.server_port}/", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
