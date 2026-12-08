"""Insert a headerless depth_m speed_m_per_s table into an existing Stonefish scene."""
import argparse
import sys
import xml.etree.ElementTree as ET

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("scene")
parser.add_argument("table", help="two whitespace-separated columns, shallowest first")
args = parser.parse_args()
tree = ET.parse(args.scene, parser=ET.XMLParser(target=ET.TreeBuilder(insert_comments=True)))
ocean = tree.find("./environment/ocean")
if ocean is None:
    parser.error("scene must define environment/ocean")
profile = ocean.find("sound_speed_profile")
if profile is None:
    profile = ET.SubElement(ocean, "sound_speed_profile")
else:
    profile.clear()
with open(args.table, encoding="utf-8") as stream:
    for line_number, line in enumerate(stream, 1):
        fields = line.split("#", 1)[0].split()
        if not fields:
            continue
        if len(fields) != 2:
            parser.error(f"line {line_number}: expected depth and sound speed")
        ET.SubElement(profile, "point", depth=fields[0], speed=fields[1])
if not len(profile):
    parser.error("empty profile table")
tree.write(sys.stdout.buffer, encoding="utf-8", xml_declaration=True)
