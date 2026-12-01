"""Export Arduino data from the Flask server to powerbi_data.csv."""
import argparse
from pathlib import Path
from urllib.request import urlopen

BASE = Path(__file__).resolve().parent
DEFAULT_URL = 'http://127.0.0.1:5000/api/sensors/export.csv?source=device'


def export(url=DEFAULT_URL):
    with urlopen(url, timeout=10) as response:
        data = response.read()
    output = BASE / 'powerbi_data.csv'
    temporary = output.with_suffix('.tmp')
    temporary.write_bytes(data)
    temporary.replace(output)
    print('Updated:', output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--url', default=DEFAULT_URL)
    args = parser.parse_args()
    export(args.url)
