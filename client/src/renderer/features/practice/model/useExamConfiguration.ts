import { useCallback, useEffect, useRef, useState, type FormEvent } from "react";
import type { AvailableQuestionType } from "@shared/models";
import type { ExamConfigInput } from "@shared/protocol";
import { useExamGateway } from "@/features/exam/model/gateway";
import { buildExamConfig, type ExamConfigDraft } from "./validation";

export function useExamConfiguration(onSubmit?: (config:ExamConfigInput)=>Promise<void>, blocked = false) {
  const api = useExamGateway();
  const [draft,setDraft]=useState<ExamConfigDraft>({mode:"total",level:"N5",topic:"",minutes:"30",
    counts:{"1":"10","2":"0","3":"0","4":"0","5":"0"},rows:[]});
  const [catalog,setCatalog]=useState<Awaited<ReturnType<typeof api.getRoomCreationCatalog>> | null>(null);
  const [types,setTypes]=useState<AvailableQuestionType[]>([]);
  const [catalogError,setCatalogError]=useState(""),[typesError,setTypesError]=useState(""),[error,setError]=useState("");
  const [typesLoading,setTypesLoading]=useState(false),[busy,setBusy]=useState(false);
  const [retryVersion,setRetryVersion]=useState(0);
  const nextId=useRef(1),inFlight=useRef(false);
  const loadCatalog=useCallback(()=>setRetryVersion(v=>v+1),[]);
  useEffect(()=>{if(!blocked)setError("");},[blocked]);
  useEffect(()=>{
    let active=true;setCatalogError("");
    void api.getRoomCreationCatalog().then(value=>{if(active)setCatalog(value);})
      .catch(e=>{if(active)setCatalogError(e instanceof Error?e.message:"Không thể tải danh mục.");});
    return()=>{active=false;};
  },[retryVersion,api]);
  useEffect(()=>{
    let active=true;setTypes([]);setTypesError("");
    if(draft.mode!=="by_type" || !draft.level){setTypesLoading(false);return;}
    setTypesLoading(true);
    void api.getAvailableRoomTypes(draft.level,draft.topic?Number(draft.topic):null)
      .then(value=>{if(active)setTypes(value);})
      .catch(e=>{if(active)setTypesError(e instanceof Error?e.message:"Không thể tải dạng bài.");})
      .finally(()=>{if(active)setTypesLoading(false);});
    return()=>{active=false;};
  },[draft.level,draft.topic,draft.mode,retryVersion,api]);
  function update(patch: Partial<ExamConfigDraft>){
    setError("");
    const changedFilter=("level" in patch && patch.level!==draft.level) || ("topic" in patch && patch.topic!==draft.topic);
    let next={...draft,...patch};
    if(next.mode==="by_type" && !next.level) next.level="N5";
    if(changedFilter && draft.rows.length){
      next.rows=[];
    }
    setDraft(next);
  }
  function addRow(){update({rows:[...draft.rows,{id:nextId.current++,type:"",difficulty:"any",quantity:"1"}]});}
  function patchRow(id:number,patch:Partial<ExamConfigDraft["rows"][number]>){update({rows:draft.rows.map(row=>row.id===id?{...row,...patch}:row)});}
  const minutes=Number(draft.minutes)||0;
  let config: ReturnType<typeof buildExamConfig> | null=null,validationError="";
  try{config=buildExamConfig(draft);}catch(e){validationError=e instanceof Error?e.message:"Cấu hình không hợp lệ.";}
  const total=draft.mode==="total"?Object.values(draft.counts).reduce((n,s)=>n+(Number(s)||0),0):null;
  const units=draft.rows.reduce((n,row)=>n+(Number(row.quantity)||0),0);
  const invalidTypes=draft.mode==="by_type" && (typesLoading || !!typesError || draft.rows.some(row=>!types.some(t=>t.question_type===row.type)));
  async function handleSubmit(event:FormEvent){
    event.preventDefault();if(inFlight.current || blocked || !onSubmit)return;setError("");
    try {
      const input=buildExamConfig(draft);
      if(!catalog || catalogError || invalidTypes) throw new Error("Vui lòng kiểm tra lại danh mục và các dạng bài đã chọn.");
      inFlight.current=true;setBusy(true);
      await onSubmit(input);
    }catch(e){setError(e instanceof Error?e.message:"Không thể gửi cấu hình. Vui lòng thử lại.");}
    finally{inFlight.current=false;setBusy(false);}
  }
  return {previewOnly:api.previewOnly,draft,catalog,catalogError,types,typesError,typesLoading,error,busy,minutes,total,units,validationError,
    canSubmit:!!config && !!catalog && !catalogError && !invalidTypes && !busy && !blocked,
    update,addRow,patchRow,handleSubmit,retry:loadCatalog};
}
