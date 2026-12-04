#!/usr/bin/env python3
# Hitung RP_CREATOR_TAG dari id perangkat (16 hex, sama dgn devRegId() di firmware). CREATOR_BADGE_V1
import sys, hashlib
if len(sys.argv) != 2 or len(sys.argv[1]) != 16:
    sys.exit("pakai: python3 tools/creator_tag.py <id perangkat 16 hex>")
print(hashlib.sha256(b"ren_phone_creator" + sys.argv[1].encode()).hexdigest()[:16])
