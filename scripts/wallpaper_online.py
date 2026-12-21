#!/usr/bin/env python3
"""rei online wallpapers: Wallhaven.

Usage:
  wallpaper_online.py --search PROVIDER QUERY PAGE WIDTH THUMBDIR [SORT [SEED]]
        WIDTH is the screen width wanted (1920, 2560, 3840); SORT: toplist, hot, date_added,
        random, views, favorites, relevance.
        tab separated lines on stdout. First: "pages<TAB>N<TAB>SEED" and then one line per picture
        (id, thumbnail file, full url, width, height, author, title);
        or one line "error<TAB>auth(0|1)<TAB>message"
  wallpaper_online.py --download PROVIDER ID URL DESTINATION_WITHOUT_EXTENSION
        prints the path of the saved file
"""
import concurrent.futures
import json
import os
import re
import sys
import urllib.error
import urllib.parse
import urllib.request

UA = "rei-wallpapers/1.0"


# ---------------------------------------------------------------- http
class ApiError(Exception):
    def __init__(self, msg, auth=False):
        super().__init__(msg)
        self.auth = auth


SAFE_ID = re.compile(r"^[A-Za-z0-9_-]{1,64}$")


def http_get(url, headers=None, binary=False, max_bytes=0):
    if urllib.parse.urlparse(url).scheme not in ("http", "https"):
        raise ApiError("Unsupported address.")
    req = urllib.request.Request(url, headers={"User-Agent": UA, **(headers or {})})
    try:
        with urllib.request.urlopen(req, timeout=25) as r:
            if binary and max_bytes:
                data = r.read(max_bytes + 1)
                if len(data) > max_bytes:
                    raise ApiError("The file is too large.")
            else:
                data = r.read()
            return (data, r.headers.get("Content-Type", "")) if binary else json.loads(data.decode("utf-8", "replace"))
    except urllib.error.HTTPError as e:
        if e.code in (401, 403):
            raise ApiError("The service rejected the key.", auth=True)
        if e.code == 429:
            raise ApiError("Too many requests: the free limit was reached. Try again in a while.")
        raise ApiError(f"The service answered with an error ({e.code}).")
    except (urllib.error.URLError, TimeoutError, OSError):
        raise ApiError("No connection to the service.")
    except ValueError:
        raise ApiError("The service sent something unexpected.")


# ---------------------------------------------------------------- the provider: returns (items, pages, seed)
def item(pid, thumb, full, title="", author="", w=0, h=0):
    return {"id": str(pid), "thumb": thumb, "full": full, "title": title or "", "author": author or "", "w": w or 0, "h": h or 0}


WALLHAVEN_SORTS = ("toplist", "hot", "date_added", "random", "views", "favorites", "relevance")


def search_wallhaven(query, page, width, sort="toplist", seed=""):
    if sort not in WALLHAVEN_SORTS:
        sort = "toplist"
    q = {"categories": "111", "purity": "100", "page": page, "atleast": f"{width}x{round(width * 9 / 16)}", "ratios": "16x9,16x10", "sorting": sort}
    if query:
        q["q"] = query
    if sort == "toplist":
        q["topRange"] = "1y"
    if sort == "random" and seed:
        q["seed"] = seed  # Use the same shuffle seed for every page, or pages would repeat
    d = http_get("https://wallhaven.cc/api/v1/search?" + urllib.parse.urlencode(q))
    items = [item(x["id"], x["thumbs"]["large"], x["path"], "", "", x.get("dimension_x"), x.get("dimension_y")) for x in d.get("data", [])]
    meta = d.get("meta", {})
    return items, int(meta.get("last_page", 1) or 1), str(meta.get("seed") or "")


SEARCH = {"wallhaven": search_wallhaven}


def fetch_thumb(provider, it, thumbdir):
    if not SAFE_ID.match(str(it["id"])):
        raise ValueError("bad id")
    path = os.path.join(thumbdir, f"{provider}_{it['id']}.jpg")
    if not os.path.exists(path):
        data, _ = http_get(it["thumb"], binary=True, max_bytes=8 * 1024 * 1024)
        with open(path + ".part", "wb") as f:
            f.write(data)
        os.replace(path + ".part", path)
    it["thumb"] = path
    return it


def prune(thumbdir, keep=500):
    try:
        files = sorted((os.path.join(thumbdir, n) for n in os.listdir(thumbdir)), key=os.path.getmtime, reverse=True)
        for f in files[keep:]:
            os.remove(f)
    except OSError:
        pass


def search(provider, query, page, width, thumbdir, sort="", seed=""):
    try:
        if provider not in SEARCH:
            raise ApiError("Unknown provider.")
        items, pages, seed_out = SEARCH[provider](query, page, width, sort, seed)
        os.makedirs(thumbdir, exist_ok=True)
        out = []
        with concurrent.futures.ThreadPoolExecutor(max_workers=8) as ex:
            futs = [ex.submit(fetch_thumb, provider, it, thumbdir) for it in items]
            for f in futs:
                try:
                    out.append(f.result())
                except Exception:
                    pass
        prune(thumbdir)
        clean = lambda v: str(v).replace("\t", " ").replace("\n", " ").replace("\r", " ")
        lines = [f"pages\t{pages}\t{clean(seed_out)}"]
        for it in out:
            lines.append("\t".join(clean(it[k]) for k in ("id", "thumb", "full", "w", "h", "author", "title")))
        print("\n".join(lines))
    except ApiError as e:
        print(f"error\t{1 if e.auth else 0}\t{e}")
    except Exception:  # Report unexpected errors as a message, never as a traceback
        print("error\t0\tSomething went wrong while asking the service.")


def download(provider, pid, url, dest):
    if not SAFE_ID.match(str(pid)):
        print("error: bad id")
        return 1
    try:
        data, ctype = http_get(url, binary=True, max_bytes=64 * 1024 * 1024)
        ext = ".png" if "png" in ctype else ".webp" if "webp" in ctype else ".jpg"
        parent = os.path.dirname(dest)
        if parent:
            os.makedirs(parent, exist_ok=True)
        path = dest + ext
        with open(path + ".part", "wb") as f:
            f.write(data)
        os.replace(path + ".part", path)
        print(path)
        return 0
    except ApiError as e:
        print("error: " + str(e))
        return 1


def main(a):
    if a[:1] == ["--search"] and len(a) >= 6:
        search(a[1], a[2], int(a[3]) if a[3].isdigit() else 1, int(a[4]) if a[4].isdigit() else 1920, a[5], a[6] if len(a) > 6 else "", a[7] if len(a) > 7 else "")
    elif a[:1] == ["--download"] and len(a) >= 5:
        return download(a[1], a[2], a[3], a[4])
    else:
        print(__doc__)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
