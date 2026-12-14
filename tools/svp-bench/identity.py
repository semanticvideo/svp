"""Strict package validation and the benchmark's narrow build-metadata rules."""
import hashlib
import json
import struct
import subprocess
from zipfile import ZIP_STORED, ZipFile

from common import command, digest, require

MANIFEST = "manifest.json"
INDEX = "index/index_manifest.json"
DATABASE = "index/index.sqlite"
METADATA_MEMBERS = {MANIFEST, INDEX, DATABASE}
# Keep comparisons bounded for archives with multi-gigabyte source members.
STREAM_BLOCK_BYTES = 4 * 1024 * 1024

# PKWARE APPNOTE fixed record layouts and unsigned 32-bit offset sentinel.
LOCAL = struct.Struct("<4s5H3I2H")
CENTRAL = struct.Struct("<4s6H3I5H2I")
END = struct.Struct("<4s4H2IH")
ZIP64_END = struct.Struct("<4sQ2H2I4Q")
ZIP64_LOCATOR = struct.Struct("<4sIQI")
ZIP_EXTRA_HEADER = struct.Struct("<HH")
ZIP64_WORD = struct.Struct("<Q")
ZIP64_EXTRA_ID = 0x0001
ZIP32_LIMIT = (1 << 32) - 1
DATA_DESCRIPTOR_FLAG = 1 << 3


def strict(validator, package):
    result = json.loads(command([validator, "validate", package, "--json"]))
    require(result["status"] == "valid", f"strict validation failed: {package}")
    return result


def metadata(archive):
    created = json.loads(archive.read(MANIFEST))["created_utc"]
    index = json.loads(archive.read(INDEX))
    return {MANIFEST: (created,), DATABASE: (created,), INDEX: (
        index["created_from"]["manifest_blake3"], index["logical_rows_blake3"],
        index["sqlite_file_blake3"],
    )}


def replace_values(raw, values):
    for value in values:
        token = value.encode()
        require(token and token in raw, f"expected package metadata is absent: {value}")
        raw = raw.replace(token, b"0" * len(token))
    return raw


def chunk_equal(left, right, size=None):
    remaining = size
    while remaining is None or remaining:
        block = STREAM_BLOCK_BYTES if remaining is None else min(remaining, STREAM_BLOCK_BYTES)
        first = left.read(block)
        if first != right.read(block):
            return False
        if len(first) != block:
            return remaining is None
        if remaining is not None:
            remaining -= len(first)
    return True


def exact(stream, size):
    data = stream.read(size)
    require(len(data) == size, "truncated ZIP record")
    return data


def normalized_central_extra(extra, header, item):
    """Validate the ZIP64 size/offset fields whose ZIP32 fields are sentinels."""
    if header[-1] != ZIP32_LIMIT:
        require(header[-1] == item.header_offset, f"wrong ZIP header offset: {item.filename}")
        header[-1] = 0
        return extra

    cursor = 0
    while cursor + ZIP_EXTRA_HEADER.size <= len(extra):
        field_id, length = ZIP_EXTRA_HEADER.unpack_from(extra, cursor)
        first = cursor + ZIP_EXTRA_HEADER.size
        end = first + length
        require(end <= len(extra), f"truncated ZIP extra field: {item.filename}")
        if field_id == ZIP64_EXTRA_ID:
            offset = first
            for sentinel, expected in ((header[9], item.file_size), (header[8], item.compress_size),
                                       (header[-1], item.header_offset)):
                if sentinel == ZIP32_LIMIT:
                    require(offset + ZIP64_WORD.size <= end and ZIP64_WORD.unpack_from(extra, offset)[0] == expected,
                            f"invalid ZIP64 size or offset: {item.filename}")
                    offset += ZIP64_WORD.size
            # Only the verified offset can move as normalized metadata changes.
            return extra[:offset - ZIP64_WORD.size] + ZIP64_WORD.pack(0) + extra[offset:]
        cursor = end
    raise ValueError(f"missing ZIP64 header offset: {item.filename}")


def archive_headers(package, archive):
    """Fingerprint all ZIP structure and all unchanged compressed streams."""
    local, central = {}, {}
    with package.open("rb") as stream:
        for item in archive.infolist():
            require(item.header_offset == stream.tell() and not item.flag_bits & DATA_DESCRIPTOR_FLAG,
                    f"unsupported ZIP layout for {item.filename}")
            header = list(LOCAL.unpack(exact(stream, LOCAL.size)))
            require(header[0] == b"PK\x03\x04", f"invalid local ZIP header: {item.filename}")
            version = header[1]
            header[4:6] = [0, 0]  # DOS modification time and date
            if item.filename in METADATA_MEMBERS:
                header[6:8] = [0, 0]  # CRC and compressed size depend on the metadata bytes
            name_and_extra = exact(stream, header[-2] + header[-1])
            checksum = hashlib.sha256(LOCAL.pack(*header) + name_and_extra)
            if item.compress_type == ZIP_STORED or item.filename in METADATA_MEMBERS:
                stream.seek(item.compress_size, 1)
            else:
                remaining = item.compress_size
                while remaining:
                    block = exact(stream, min(remaining, STREAM_BLOCK_BYTES))
                    checksum.update(block)
                    remaining -= len(block)
            local[item.filename] = {"sha256": checksum.hexdigest(), "extract_version": version}
        require(stream.tell() == archive.start_dir, "ZIP bytes between local and central records")
        for item in archive.infolist():
            header = list(CENTRAL.unpack(exact(stream, CENTRAL.size)))
            require(header[0] == b"PK\x01\x02", f"invalid central ZIP header: {item.filename}")
            name_size, extra_size, comment_size = header[10:13]
            name, extra, comment = (exact(stream, size) for size in (name_size, extra_size, comment_size))
            extra = normalized_central_extra(extra, header, item)
            header[5:7] = [0, 0]
            if item.filename in METADATA_MEMBERS:
                header[7:9] = [0, 0]
            central[item.filename] = hashlib.sha256(CENTRAL.pack(*header) + name + extra + comment).hexdigest()
        directory_end = stream.tell()
        marker = exact(stream, len(b"PK\x05\x06"))
        stream.seek(directory_end)
        trailer = b""
        if marker == b"PK\x06\x06":
            end64 = list(ZIP64_END.unpack(exact(stream, ZIP64_END.size)))
            require(end64[-1] == archive.start_dir, "wrong ZIP64 central directory offset")
            end64[-1] = 0
            locator_at = stream.tell()
            locator = list(ZIP64_LOCATOR.unpack(exact(stream, ZIP64_LOCATOR.size)))
            require(locator[0] == b"PK\x06\x07" and locator[2] == directory_end,
                    "wrong ZIP64 locator")
            require(locator_at == directory_end + ZIP64_END.size, "unsupported ZIP64 trailer")
            locator[2] = 0
            trailer = ZIP64_END.pack(*end64) + ZIP64_LOCATOR.pack(*locator)
        end = list(END.unpack(exact(stream, END.size)))
        require(end[0] == b"PK\x05\x06" and end[-2] == min(ZIP32_LIMIT, archive.start_dir),
                "wrong ZIP central directory offset")
        end[-2] = 0
        trailer += END.pack(*end) + exact(stream, end[-1])
        require(not stream.read(1), "unexpected bytes after ZIP trailer")
    return local, central, hashlib.sha256(trailer).hexdigest()


def compare(validator, before, after):
    """Return differences, including local extraction versions, for the report."""
    strict(validator, before)
    strict(validator, after)
    hashes = [digest(before), digest(after)]
    with ZipFile(before) as left, ZipFile(after) as right:
        a, b = left.namelist(), right.namelist()
        require(len(a) == len(set(a)) and len(b) == len(set(b)), "duplicate ZIP names")
        changed = sorted(set(a) ^ set(b))
        left_metadata, right_metadata = metadata(left), metadata(right)
        for name in sorted(set(a) & set(b)):
            if name in METADATA_MEMBERS:
                equal = replace_values(left.read(name), left_metadata[name]) == replace_values(
                    right.read(name), right_metadata[name])
            else:
                with left.open(name) as first, right.open(name) as second:
                    equal = chunk_equal(first, second)
            if not equal:
                changed.append(name)
        first, second = archive_headers(before, left), archive_headers(after, right)
        local = {name: [first[0].get(name), second[0].get(name)] for name in set(a) | set(b)
                 if first[0].get(name) != second[0].get(name)}
        central = sorted(name for name in set(a) | set(b) if first[1].get(name) != second[1].get(name))
    try:
        command([validator, "validate", "--equivalent", before, after, "--ignore-build-metadata", "--json"])
        equivalent = True
    except subprocess.CalledProcessError:
        equivalent = False
    return {
        "sha256": hashes, "literal": hashes[0] == hashes[1],
        "members_changed": changed, "local_headers_changed": local,
        "central_records_changed": central, "order_changed": a != b,
        "trailer_changed": first[2] != second[2], "validator_equivalent": equivalent,
        "normalized": equivalent and not (changed or local or central or a != b or first[2] != second[2]),
    }
