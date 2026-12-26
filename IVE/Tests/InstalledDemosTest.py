import json
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile


def check_demos(binary: Path, root: Path):
	windows = sys.platform == "win32"
	ive = binary / ("ADAPT-IVE.exe" if windows else "ADAPT-IVE")
	checker = binary / ("ADAPT-IVE-ReaderCheck.exe" if windows else "ADAPT-IVE-ReaderCheck")
	workflows = root / "workflows"

	# ZIPを展開した場所のReaderとデータを直接指定する。既存のユーザー用Readerを参照させない。
	# 震源と海岸線は同じReaderで別々のTreeになる。複数出力のデモは出力名も照合する。
	for reader, data, output, count in (
		("JapanEarthquakes", "Japan.tsv", "", 11200),
		("JapanEarthquakes", "JapanCoastline.tsv", "", 1556),
		("GermanyFlights", "Germany.tsv", "flights", 418),
		("CMSFourLeptons", "CMS.tsv", "leptons", 3),
	):
		library = root / "plugins/readers" / (reader + ".dll" if windows else f"lib{reader}.dylib")
		if not windows:
			subprocess.run(["codesign", "--verify", "--strict", library], check=True)
		result = subprocess.check_output([checker, library, workflows / data], timeout=30)
		trees = {item["name"]: item["layers"] for item in json.loads(result)["outputs"]}
		actual = trees[output][1]["count"]
		assert actual == count, (data, actual, count)
		print(f"{data} verified ({actual} rows)")

	# 本体の構文検証を使う。日本語コメントと改行はJSONの1要求にまとめて標準入力で渡す。
	for kind, path in (
		("workflow", workflows / "Japan.yaml"),
		("workflow", workflows / "Germany.yaml"),
		("workflow", workflows / "CMS.yaml"),
		("calculation", root / "calculations/CMSPair.yaml"),
	):
		payload = {kind + "_yaml": path.read_text(encoding="utf-8")}
		result = subprocess.check_output([ive, "--validate-" + kind], input=json.dumps(payload).encode() + b"\n", timeout=30)
		assert json.loads(result)["valid"], (path, result)
		print(f"{path.name} verified")


if __name__ == "__main__":
	# 配布するZIPを別の場所に展開し、ビルド先にしか存在しないファイルを検出する。
	with TemporaryDirectory() as temporary, ZipFile(sys.argv[2]) as archive:
		root = Path(temporary) / "ADAPT-IVE"
		archive.extractall(root)
		check_demos(Path(sys.argv[1]), root)
