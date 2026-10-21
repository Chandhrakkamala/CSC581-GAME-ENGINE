"""Render recorded means and sample deviations with bundled ReportLab/PDFium."""
import argparse
import json
from pathlib import Path
from reportlab.graphics.shapes import Drawing, String, Line
from reportlab.graphics.charts.lineplots import LinePlot
from reportlab.graphics import renderSVG, renderPDF
from reportlab.lib import colors
import pypdfium2 as pdfium

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('directory', type=Path)
args = parser.parse_args()
data = json.loads((args.directory / 'summary.json').read_text())
metadata = json.loads((args.directory / 'metadata.json').read_text())
for family, field, label in [('clients', 'clients', 'Connected clients'), ('moving', 'moving', 'Moving objects'), ('static', 'static', 'Static objects')]:
    series = [sorted([r for r in data if r['family'] == family and r['format'] == codec], key=lambda r: r[field]) for codec in ['text', 'binary']]
    if not all(series):
        continue
    drawing = Drawing(660, 400)
    plot = LinePlot()
    plot.x, plot.y, plot.width, plot.height = 85, 90, 520, 250
    plot.data = [[(r[field], r['mean_ms']) for r in rows] for rows in series]
    low, high = min(r[field] for rows in series for r in rows), max(r[field] for rows in series for r in rows)
    ymax = max(r['mean_ms'] + (r['stdev_ms'] or 0) for rows in series for r in rows) * 1.15
    plot.xValueAxis.valueMin, plot.xValueAxis.valueMax = low, high
    plot.xValueAxis.valueSteps = sorted({r[field] for rows in series for r in rows})
    plot.yValueAxis.valueMin, plot.yValueAxis.valueMax = 0, ymax
    palette = [colors.HexColor('#245a81'), colors.HexColor('#a04726')]
    for i, color in enumerate(palette):
        plot.lines[i].strokeColor = color
        plot.lines[i].strokeWidth = 1.5
    drawing.add(plot)
    for i, rows in enumerate(series):
        for row in rows:
            x = plot.x + (row[field] - low) / (high - low) * plot.width
            y = plot.y + row['mean_ms'] / ymax * plot.height
            error = (row['stdev_ms'] or 0) / ymax * plot.height
            for a, b, c, d in [(x, y-error, x, y+error), (x-4, y-error, x+4, y-error), (x-4, y+error, x+4, y+error)]:
                drawing.add(Line(a,b,c,d,strokeColor=palette[i]))
    drawing.add(String(330, 375, f'Text and binary snapshots: {label.lower()}', fontSize=15, textAnchor='middle'))
    drawing.add(String(330, 355, f'{metadata["iterations"]:,} complete iterations; error bars show sample standard deviation', fontSize=10, textAnchor='middle'))
    drawing.add(String(330, 48, label, fontSize=11, textAnchor='middle'))
    drawing.add(String(85, 345, 'Elapsed time (ms)', fontSize=10))
    for i, codec in enumerate(['Text', 'Binary']):
        drawing.add(Line(240+i*110, 25, 260+i*110, 25, strokeColor=palette[i], strokeWidth=2))
        drawing.add(String(267+i*110, 21, codec, fontSize=10))
    drawing.add(String(330, 5, f'Localhost subprocesses; {metadata["repetitions"]} trials/condition; static definitions transfer once.', fontSize=8, textAnchor='middle'))
    renderSVG.drawToFile(drawing, str(args.directory / f'{family}.svg'))
    document = pdfium.PdfDocument(renderPDF.drawToString(drawing))
    document[0].render(scale=2).to_pil().save(args.directory / f'{family}.png')
    document.close()
