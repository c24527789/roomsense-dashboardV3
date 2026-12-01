"""Refresh the Power BI CSV every 30 seconds while Flask is running."""
import argparse
import time
from export_powerbi import export, DEFAULT_URL

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--url', default=DEFAULT_URL)
    args = parser.parse_args()
    try:
        while True:
            try:
                export(args.url)
            except OSError as exc:
                print('Export failed; will retry:', exc)
            time.sleep(30)
    except KeyboardInterrupt:
        print('\nExport stopped.')
