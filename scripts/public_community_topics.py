"""Bounded, anonymous public Discourse topic snapshots for the marketing site.

Only numeric IDs from the four approved public categories and the verified
welcome topic are rendered. No HTML, user profiles, credentials or private
content are copied. Production builds may refresh; ordinary tests are offline.
"""
from datetime import date, datetime, timezone
from html import escape
import json
from pathlib import Path
import re
import time
import unicodedata
from urllib.error import HTTPError, URLError
from urllib.request import HTTPRedirectHandler, Request, build_opener

ROOT = Path(__file__).resolve().parents[1]
TOPIC_SNAPSHOT = ROOT / "content/community_topics.json"
MAX_RESPONSE = 256 * 1024
MAX_TOPICS = 6
TOPIC_KEYS = {"id", "title", "category", "date"}


def clean_title(value):
    if not isinstance(value, str):
        return ""
    # Remove controls/bidi overrides; escape all output at its HTML boundary.
    value = " ".join("".join(c for c in value if unicodedata.category(c) not in ("Cc", "Cf")).split())
    # Discourse serializes the welcome's decorative wave as a shortname.
    value = re.sub(r"\s*:wave:\s*$", "", value).strip()
    return value[:160]


def valid_date(value):
    if not isinstance(value, str) or not re.fullmatch(r"\d{4}-\d\d-\d\d", value):
        return None
    try:
        return date.fromisoformat(value).isoformat()
    except ValueError:
        return None


def topic_day(value):
    if not isinstance(value, str) or len(value) > 64:
        return None
    try:
        parsed = datetime.fromisoformat(value.replace("Z", "+00:00"))
        if parsed.tzinfo is None:
            return None
        return parsed.astimezone(timezone.utc).date().isoformat()
    except (ValueError, OverflowError):
        return None


def validate_snapshot(snapshot, config):
    if (not isinstance(snapshot, dict) or
            set(snapshot) != {"schemaVersion", "origin", "checkedDate", "topics"} or
            type(snapshot["schemaVersion"]) is not int or snapshot["schemaVersion"] != 1 or
            snapshot["origin"] != config["origin"] or not valid_date(snapshot["checkedDate"]) or
            not isinstance(snapshot["topics"], list) or len(snapshot["topics"]) > MAX_TOPICS):
        raise ValueError("Invalid community public-topic snapshot")
    ids = set()
    for item in snapshot["topics"]:
        if (not isinstance(item, dict) or set(item) != TOPIC_KEYS or
                type(item["id"]) is not int or not 0 < item["id"] <= 2147483647 or
                item["id"] in ids or not isinstance(item["title"], str) or
                not item["title"] or clean_title(item["title"]) != item["title"] or
                (item["date"] is not None and not valid_date(item["date"])) or
                not isinstance(item["category"], str) or
                item["category"] not in set(config["categories"]) | {"welcome"} or
                (item["category"] == "welcome") != (item["id"] == config["welcomeTopic"]["id"])):
            raise ValueError("Invalid admitted public topic")
        ids.add(item["id"])
    return snapshot


def parse_latest(payload, config, checked_date):
    """Read only allowed public fields from an anonymous, bounded latest.json."""
    if not isinstance(payload, bytes) or not 0 < len(payload) <= MAX_RESPONSE:
        raise ValueError("Forum response size invalid")
    try:
        data = json.loads(payload)
    except RecursionError as exc:
        raise ValueError("Forum response nesting invalid") from exc
    if (not isinstance(data, dict) or not isinstance(data.get("topic_list"), dict) or
            not isinstance(data["topic_list"].get("topics"), list)):
        raise ValueError("Forum latest schema invalid")
    allowed = {value["id"]: key for key, value in config["categories"].items()}
    welcome = config["welcomeTopic"]["id"]
    seen = set()
    topics = []
    for raw in data["topic_list"]["topics"][:100]:
        if not isinstance(raw, dict):
            continue
        ident = raw.get("id")
        if type(ident) is not int or not 0 < ident <= 2147483647 or ident in seen:
            continue
        category_id = raw.get("category_id")
        category = "welcome" if ident == welcome else allowed.get(category_id) if type(category_id) is int else None
        if not category:
            continue
        title = clean_title(raw.get("title"))
        if not title:
            continue
        lower = title.casefold()
        # Discourse's automatically generated category-about records do not
        # count as user discussions. Keep the actual owner welcome explicitly.
        if ident != welcome and (lower.startswith("tentang kategori ") or
                                   (lower.startswith("about the ") and lower.endswith(" category"))):
            continue
        seen.add(ident)
        topics.append({"id": ident, "title": title, "category": category,
                       "date": topic_day(raw.get("last_posted_at")) or topic_day(raw.get("created_at"))})
        if len(topics) == MAX_TOPICS:
            break
    return validate_snapshot({"schemaVersion": 1, "origin": config["origin"],
                              "checkedDate": checked_date, "topics": topics}, config)


class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        # Do not follow a redirect to any other URL, even on the same host.
        return None


def fetch_latest(config):
    url = config["origin"] + "/latest.json"
    request = Request(url, headers={"Accept": "application/json", "User-Agent": "ArSonMix-Public-Community/1"})
    with build_opener(NoRedirect()).open(request, timeout=4) as response:
        if response.geturl() != url or response.status != 200:
            raise ValueError("Unexpected forum response")
        # Bound both bytes and the accumulated read interval. read1 performs a
        # single buffered read, so a slowly trickling response cannot extend
        # the build indefinitely. Socket timeout remains four seconds.
        chunks = []
        total = 0
        deadline = time.monotonic() + 4
        while total <= MAX_RESPONSE:
            if time.monotonic() > deadline:
                raise TimeoutError("Forum read deadline exceeded")
            chunk = response.read1(min(16384, MAX_RESPONSE + 1 - total))
            if not chunk:
                break
            chunks.append(chunk)
            total += len(chunk)
        body = b"".join(chunks)
    return parse_latest(body, config, datetime.now(timezone.utc).date().isoformat())


def load_public_topics(config, refresh=False):
    # The committed fallback is a real previously verified public snapshot.
    # Build output never substitutes fictitious topics. A valid *empty* fresh
    # response is authoritative and is not replaced by an older snapshot.
    empty = {"schemaVersion": 1, "origin": config["origin"],
             "checkedDate": "2026-12-23", "topics": []}
    try:
        fallback = validate_snapshot(json.loads(TOPIC_SNAPSHOT.read_text(encoding="utf-8")), config)
    except (OSError, ValueError):
        fallback = empty
    if refresh:
        try:
            return fetch_latest(config)
        except (OSError, ValueError, URLError, HTTPError):
            # No error that could contain remote response text is logged.
            print("Community feed unavailable; retaining verified offline snapshot.")
    return fallback


def topic_href(config, topic):
    ident = topic["id"]
    if ident == config["welcomeTopic"]["id"]:
        return config["origin"] + "/t/" + config["welcomeTopic"]["slug"] + "/" + str(ident)
    # IDs are validated above. No untrusted slug, URL or query reaches the DOM.
    return config["origin"] + "/t/" + str(ident)


def display_day(value, id_lang):
    day = date.fromisoformat(value)
    months = ("Jan","Feb","Mar","Apr","Mei","Jun","Jul","Agu","Sep","Okt","Nov","Des") if id_lang else ("Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec")
    return f"{day.day} {months[day.month-1]} {day.year}" if id_lang else f"{months[day.month-1]} {day.day}, {day.year}"


def render_topic_rows(snapshot, config, *, id_lang, limit=MAX_TOPICS):
    if not snapshot or not snapshot["topics"]:
        return '<p class="community-topic-empty">' + ("Belum ada diskusi yang bisa ditampilkan. Buka forum untuk melihat yang terbaru." if id_lang else "No discussions to show yet. Open the forum for the latest.") + '</p>'
    labels = {
        "welcome": ("Community", "Komunitas"),
        "help": ("Help", "Bantuan"),
        "presets": ("Presets", "Preset"),
        "tutorials": ("Tutorials", "Tutorial"),
        "feedback": ("Ideas & issues", "Saran & masalah"),
    }
    rows = []
    for topic in snapshot["topics"][:limit]:
        label = labels[topic["category"]][1 if id_lang else 0]
        when = ('<time datetime="' + topic["date"] + '">' + display_day(topic["date"], id_lang) + '</time>') if topic["date"] else ""
        rows.append('<li><a class="community-topic-row" href="' + escape(topic_href(config, topic)) + '">'
                    '<span class="community-topic-text"><strong>' + escape(topic["title"]) + '</strong>'
                    '<small>' + escape(label) + '</small></span>' + when + '<span aria-hidden="true">→</span></a></li>')
    checked = escape(display_day(snapshot["checkedDate"], id_lang))
    freshness = ("Cuplikan forum per " if id_lang else "Forum snapshot as of ") + checked
    return '<ul class="community-topic-list">' + "".join(rows) + '</ul><p class="community-topic-freshness">' + freshness + '</p>'
