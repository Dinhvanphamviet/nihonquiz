import type { ContentDocument, ContentNode } from "@shared/models";
import { Skeleton } from "@/components/ui/skeleton";

export function ContentDocumentView({ document, assets = {}, activeTarget = null, fills = {}, mediaPending = false }: { document: ContentDocument; assets?: Record<string, string>; activeTarget?: string | null; fills?: Record<string, string>; mediaPending?: boolean }) {
  function node(value: ContentNode, key: number): React.ReactNode {
    switch (value.type) {
      case "text": return <span key={key}>{value.text}</span>;
      case "marked_text": return <span key={key} data-mark-id={value.id} data-target-id={value.id} data-active-target={value.id === activeTarget || undefined}
        className={`${value.underline ? "underline underline-offset-4 decoration-2" : "font-semibold"} ${value.id === activeTarget ? "rounded bg-[#f0e4e2] px-1 text-[#91363a]" : ""}`}>
        {value.label && <small className="mr-1">{value.label}</small>}{value.text}</span>;
      case "ruby": return <ruby key={key}>{value.base}<rp>(</rp><rt>{value.reading}</rt><rp>)</rp></ruby>;
      case "blank": case "star": return <span key={key} data-target-id={value.id} data-active-target={value.id === activeTarget || undefined}
        data-filled-target={fills[value.id] ? true : undefined}
        className={`mx-1 inline-block min-w-12 rounded-md border-b-2 px-2 py-0.5 text-center ${value.id === activeTarget ? "border-[#a53a3d] bg-[#f0e4e2] font-semibold text-[#91363a] ring-1 ring-[#a53a3d]/25" : "border-[#b8aea3] bg-[#f6f3ee]"}`}>
        {fills[value.id] ? <>{value.type === "star" && <small className="mr-1">★</small>}{fills[value.id]}</>
          : value.type === "star" ? "★" : value.label ? `（${value.label}）` : "　"}
      </span>;
      case "line_break": return <br key={key} />;
      case "paragraph": return <div key={key} className="my-2">{value.children.map(node)}</div>;
      case "table": return <div key={key} className="my-4 overflow-x-auto"><table className="border-collapse text-base"><tbody>{value.children.map(node)}</tbody></table></div>;
      case "table_row": return <tr key={key}>{value.children.map(node)}</tr>;
      case "table_cell": return <td key={key} className="border border-[#dfdbd4] px-3 py-2">{value.children.map(node)}</td>;
      case "image": return assets[value.asset_version_id]
        ? <img key={key} src={assets[value.asset_version_id]} alt={value.alt ?? "Hình minh họa câu hỏi"} className="my-4 max-h-80 max-w-full rounded-lg object-contain" />
        : mediaPending ? <div key={key} role="status" aria-label="Đang tải hình minh họa" className="my-4"><Skeleton className="h-40 w-full max-w-lg rounded-lg" /></div>
        : <span key={key} role="status" className="text-sm text-[#a53a3d]">Không thể tải hình minh họa.</span>;
      case "audio": return assets[value.asset_version_id]
        ? <audio key={key} controls preload="metadata" src={assets[value.asset_version_id]} className="my-4 max-w-full" aria-label="Nghe ngữ liệu câu hỏi" />
        : mediaPending ? <div key={key} role="status" aria-label="Đang tải âm thanh" className="my-4"><Skeleton className="h-12 w-80 max-w-full rounded-full" /></div>
        : <span key={key} role="status" className="text-sm text-[#a53a3d]">Không thể tải âm thanh.</span>;
    }
  }
  return <div className="whitespace-pre-wrap break-words leading-relaxed [text-wrap:pretty]">{document.blocks.map(node)}</div>;
}
