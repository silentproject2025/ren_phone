#!/usr/bin/env python3
"""Ekspor melspectrogram.onnx + embedding_model.onnx + <head>.onnx -> satu file nyxww.bin.
Pakai:  python3 export_ww.py melspectrogram.onnx embedding_model.onnx hey_nyx.onnx nyxww.bin
Format (little endian): "NYXW" u32 versi | blok STFT | blok MEL | u32 nlayer embedding | layer... | u32 nlayer head | layer...
Layer: u32 tipe, lalu parameter int, lalu float. Lihat nyxww.c (ld_*)."""
import sys, struct, numpy as np, onnx
from onnx import numpy_helper as nh
T_CONV,T_ACT,T_POOL,T_GEMM,T_LNORM,T_RELU,T_SIGM,T_FLAT=1,2,3,4,5,6,7,8
def consts(g):
    d={t.name:nh.to_array(t) for t in g.initializer}
    for n in g.node:
        if n.op_type=='Constant': d[n.output[0]]=nh.to_array(n.attribute[0].t)
    return d
def attrs(n): return {a.name:onnx.helper.get_attribute_value(a) for a in n.attribute}
def f32(a): return np.ascontiguousarray(a,dtype='<f4').tobytes()
def u32(*v): return struct.pack('<%dI'%len(v),*v)
def i32(*v): return struct.pack('<%di'%len(v),*v)

def export_embedding(path):
    g=onnx.load(path).graph; C=consts(g); out=[]; pend=None; nodes=list(g.node); i=0
    while i<len(nodes):
        n=nodes[i]; a=attrs(n)
        if n.op_type=='Conv':
            w=C[n.input[1]]; b=C[n.input[2]] if len(n.input)>2 else np.zeros(w.shape[0],np.float32)
            p=a.get('pads',[0,0,0,0]); co,ci,kh,kw=w.shape
            out.append(u32(T_CONV)+i32(co,ci,kh,kw,p[0],p[1],p[2],p[3])+f32(w)+f32(b))
        elif n.op_type=='LeakyRelu':
            assert nodes[i+1].op_type=='Max'; fl=float(C[nodes[i+1].input[1]].reshape(-1)[0])
            out.append(u32(T_ACT)+f32(np.array([a['alpha'],fl]))); i+=1
        elif n.op_type=='MaxPool':
            k=a['kernel_shape']; s=a['strides']; out.append(u32(T_POOL)+i32(k[0],k[1],s[0],s[1]))
        elif n.op_type=='Reshape': pass
        else: raise SystemExit('op tak dikenal: '+n.op_type)
        i+=1
    return out

def export_head(path):
    g=onnx.load(path).graph; C=consts(g); out=[]; nodes=[n for n in g.node if n.op_type!='Constant']
    # urutan khas: Flatten, Gemm, ReduceMean-LayerNorm (Sub,Pow,ReduceMean,Add,Sqrt,Div,Mul,Add), Relu, Gemm, Sigmoid
    print('head nodes:',[n.op_type for n in nodes])
    i=0
    while i<len(nodes):
        n=nodes[i]; a=attrs(n)
        if n.op_type=='Flatten': out.append(u32(T_FLAT))
        elif n.op_type=='Gemm':
            w=C[n.input[1]]; b=C[n.input[2]] if len(n.input)>2 else np.zeros(w.shape[0 if a.get('transB',0) else 1],np.float32)
            if not a.get('transB',0): w=w.T   # -> (out,in)
            assert a.get('alpha',1.0)==1.0 and a.get('beta',1.0)==1.0
            out.append(u32(T_GEMM)+i32(w.shape[0],w.shape[1])+f32(w)+f32(b))
        elif n.op_type=='ReduceMean':
            # LayerNorm: ReduceMean,Sub,Pow,ReduceMean,Add(eps),Sqrt,Div,Mul(gamma),Add(beta)
            seq=[x.op_type for x in nodes[i:i+9]]; assert seq[:9]==['ReduceMean','Sub','Pow','ReduceMean','Add','Sqrt','Div','Mul','Add'],seq
            eps=float(C[nodes[i+4].input[1]].reshape(-1)[0]); gam=C[nodes[i+7].input[1]]; bet=C[nodes[i+8].input[1]]
            print('layernorm eps',eps,'dim',gam.size,'axes',attrs(n))
            out.append(u32(T_LNORM)+f32(np.array([eps]))+u32(gam.size)+f32(gam)+f32(bet)); i+=8
        elif n.op_type=='Relu': out.append(u32(T_RELU))
        elif n.op_type=='Sigmoid': out.append(u32(T_SIGM))
        elif n.op_type in('Constant',): pass
        else: raise SystemExit('op head tak dikenal: '+n.op_type)
        i+=1
    return out

def main(mel,emb,head,outp):
    gm=onnx.load(mel).graph; C=consts(gm)
    wr=C['0.stft.conv_real.weight'].reshape(257,512); wi=C['0.stft.conv_imag.weight'].reshape(257,512); mw=C['1.melW']
    eL=export_embedding(emb); hL=export_head(head)
    b=b'NYXW'+u32(1)
    b+=u32(257,512,160,mw.shape[1])+f32(wr)+f32(wi)+f32(mw)
    b+=u32(len(eL))+b''.join(eL)+u32(len(hL))+b''.join(hL)
    open(outp,'wb').write(b); print('tulis',outp,len(b),'byte')
if __name__=='__main__': main(*sys.argv[1:5])
